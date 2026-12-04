# Cask

**Safe, portable, zero-dependency binary serialization for modern C++17.**

Cask is a single-header C++17 binary serialization library designed as a clean, drop-in successor to `SimpleDat`. It combines race-free atomic file saves, explicit little-endian wire encoding, RTTI-free 64-bit type fingerprints, CRC-32 integrity verification, and built-in LZ77 compression in one self-contained header (`cask.hpp`).

## Why Cask?

| Capability | Legacy SimpleDat | Cask v1.0.0 |
| :--- | :--- | :--- |
| Wire Endianness | Native host byte order | Explicit Little-Endian (cross-architecture) |
| Type Fingerprints | `typeid(T).name()` (compiler-dependent, requires RTTI) | Portable 64-bit structural FNV-1a (works with `-fno-rtti`) |
| Integrity Check | Adler-32 | CRC-32 (IEEE 802.3) + trailing-byte validation |
| Compression | None | Built-in zero-dependency LZ77 (`SaveOptions`) |
| STL Support | `string`, `vector`, `map` | Full C++17 STL (`array`, `deque`, `list`, `set`, `unordered_*`, `pair`, `tuple`, `optional`, `variant`, `chrono`, `filesystem::path`) |
| Custom Structs | 3-part macro (duplicates every field name) | Single-line `CASK_STRUCT(T, ...)` or intrusive `serialize(Archive&)` |
| Error Handling | Exceptions only | Throwing API + non-throwing `try_*` (`cask::Result<T>`) |
| Atomic Saves | Fixed `.tmp` suffix (concurrent write race) | Unique per-PID/counter `.tmp` + RAII cleanup |
| Safety Hardening | Vector bulk-read overflow risk; allowed raw pointers | Bounds-checked `ByteReader`, nesting depth guard, decompression-bomb protection |

## Quick Start

Drop `cask.hpp` into your include path and compile with C++17 or newer:

```bash
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic main.cpp -o main
```

### Basic File Save & Load

```cpp
#include "cask.hpp"
#include <iostream>
#include <string>
#include <vector>

struct Player {
    std::string name;
    int level = 1;
    std::vector<float> scores;
};
CASK_STRUCT(Player, name, level, scores)

int main() {
    Player p{"Aiko", 42, {98.5f, 99.2f, 100.0f}};

    // Atomic save with built-in LZ77 compression enabled
    cask::save("player.cask", p, cask::SaveOptions{.compress = true});

    // Type-checked, CRC-32 verified load
    Player loaded = cask::load<Player>("player.cask");
    std::cout << loaded.name << " (Lv. " << loaded.level << ")\n";
}
```

### Non-Throwing `Result<T>` API

If you prefer explicit error handling without `try`/`catch`:

```cpp
auto res = cask::try_load<Player>("player.cask");
if (!res) {
    std::cerr << "Load failed: " << res.error() << "\n";
} else {
    const Player& player = res.value();
    // use player...
}
```

### In-Memory Serialization & Header Inspection

```cpp
std::vector<std::uint8_t> bytes = cask::serialize(p, cask::SaveOptions{.compress = true});

// Inspect metadata without knowing T
cask::FileInfo info = cask::inspect(bytes);
std::cout << "Compressed: " << info.compressed
          << ", CRC valid: " << info.checksum_valid
          << ", Stored: " << info.stored_payload_size
          << " / " << info.uncompressed_payload_size << " bytes\n";

Player copy = cask::deserialize<Player>(bytes);
```

## Custom Types

Cask gives you three ways to serialize your own types:

### 1. Single-Line Macro (`CASK_STRUCT`)

List each member once (up to 32 fields). Generates both `cask::Serializer<T>` and a portable `cask::TypeTag<T>`:

```cpp
struct Vec3 { float x, y, z; };
CASK_STRUCT(Vec3, x, y, z)
```

### 2. Intrusive `serialize(Archive&)` Method

Works with private fields when declared `friend` or public:

```cpp
struct Item {
    std::string id;
    int quantity = 0;

    template <typename Archive>
    void serialize(Archive& ar) {
        ar(id, quantity);
    }
};
```

### 3. Manual Specialization

Specialize `cask::Serializer<T>` and `cask::TypeTag<T>` directly for full control over custom wire layouts.

## Supported Types

- **Scalars & Enums**: `bool`, `char`, `int8_t`..`int64_t`, `uint8_t`..`uint64_t`, `float`, `double`, `enum` / `enum class`
- **Strings & Paths**: `std::string`, `std::filesystem::path` (UTF-8)
- **Sequences**: `std::vector<T>` (including `std::vector<bool>`), `std::array<T, N>`, `std::deque<T>`, `std::list<T>`
- **Associative**: `std::map<K, V>`, `std::unordered_map<K, V>`, `std::set<T>`, `std::unordered_set<T>`
- **Vocabulary**: `std::pair<A, B>`, `std::tuple<Ts...>`, `std::optional<T>`, `std::variant<Ts...>`
- **Time**: `std::chrono::duration<Rep, Period>`, `std::chrono::time_point<Clock, Duration>`

## Wire Format Specification (v1)

All multi-byte header fields and primitive values are stored in **Little-Endian** order. Fixed header size is **28 bytes**.

| Offset | Size | Type | Description |
| :--- | :--- | :--- | :--- |
| `0` | 4 | `char[4]` | Magic bytes: `'C'`, `'A'`, `'S'`, `'K'` (`0x43 0x41 0x53 0x4B`) |
| `4` | 2 | `uint16_t` | Format version (`0x0001`) |
| `6` | 2 | `uint16_t` | Flags (`0x0001` = LZ77 compressed, `0x0002` = skip type check) |
| `8` | 8 | `uint64_t` | Portable 64-bit FNV-1a structural type fingerprint |
| `16` | 4 | `uint32_t` | Stored payload size in bytes |
| `20` | 4 | `uint32_t` | Uncompressed payload size in bytes |
| `24` | 4 | `uint32_t` | CRC-32 (IEEE 802.3) checksum of stored payload bytes |
| `28` | `N` | `uint8_t[]` | Serialized payload (raw or LZ77-compressed) |

## Configuration Macros

Define any of these before `#include "cask.hpp"` to tune safety limits:

| Macro | Default | Purpose |
| :--- | :--- | :--- |
| `CASK_MAX_FILE_BYTES` | `16 MiB` | Hard cap on file size, buffer size, and decompressed payload size |
| `CASK_MAX_COLLECTION_ELEMENTS` | `16,777,216` | Maximum element count per deserialized container |
| `CASK_MAX_NESTING_DEPTH` | `64` | Maximum container/struct recursion depth |

## Migrating from SimpleDat

- Replace `#include "SimpleDat.hpp"` with `#include "cask.hpp"` and `SimpleDat::` with `cask::`.
- Replace `SIMPLEDAT_SERIALIZER_BEGIN` / `FIELD_WRITE` / `FIELD_READ` blocks with a single `CASK_STRUCT(MyType, field1, field2)` declaration.
- If a legacy `'SDAT'` file is passed to `cask::load()` or `cask::inspect()`, Cask detects the legacy magic header and throws a `cask::VersionError` noting that the file must be re-saved in Cask v1 format.

## License

MIT License — see `LICENSE` for details.
