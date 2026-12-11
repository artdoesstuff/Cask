# Cask

**Safe, portable, zero-dependency binary serialization for modern C++17 & C++20.**

Cask is a single-header C++17/C++20 binary serialization library designed as a clean, drop-in successor to `SimpleDat`. It combines race-free atomic file saves, explicit little-endian wire encoding, RTTI-free 64-bit type fingerprints, CRC-32 integrity verification, built-in hash-chain LZ77 compression, stream I/O, and schema-evolving keyed bundles in one self-contained header (`cask.hpp`).

## Why Cask?

| Capability | Legacy SimpleDat | Cask v1.1.0 |
| :--- | :--- | :--- |
| Wire Endianness | Native host byte order | Explicit Little-Endian (cross-architecture) |
| Type Fingerprints | `typeid(T).name()` (compiler-dependent, requires RTTI) | Portable 64-bit structural FNV-1a (works with `-fno-rtti`) |
| Integrity Check | Adler-32 | CRC-32 (IEEE 802.3) + trailing-byte validation |
| Compression | None | Built-in zero-dependency hash-chain LZ77 (`SaveOptions`) |
| STL Support | `string`, `vector`, `map` | Full C++17 STL (`byte`, `monostate`, `bitset`, `complex`, `u16/u32string`, `array`, `deque`, `list`, `forward_list`, `set`/`multiset`, `map`/`multimap`, `unordered_*`, `pair`, `tuple`, `optional`, `variant`, `unique_ptr`, `chrono`, `filesystem::path`) |
| Schema Evolution | None | Keyed section store (`cask::Bundle`) + intrusive `Archive::is_reading` |
| I/O Targets | Files only | Atomic files (with optional `create_directories`), in-memory buffers, and sequential `std::istream`/`std::ostream` frames |
| Custom Structs | 3-part macro (duplicates every field name) | Single-line `CASK_STRUCT(T, ...)` (up to 64 fields), `CASK_EMPTY_STRUCT(T)`, or intrusive `serialize(Archive&)` |
| Error Handling | Exceptions only | Throwing API + non-throwing `try_*` (`cask::Result<T>`) |
| Atomic Saves | Fixed `.tmp` suffix (concurrent write race) | Unique per-PID/counter `.tmp` + RAII cleanup |
| Safety Hardening | Vector bulk-read overflow risk; allowed raw pointers | Bounds-checked `ByteReader`, nesting depth guard, decompression-bomb protection |

## Quick Start

### Single Header

Drop `cask.hpp` into your include path and compile with C++17 or C++20:

```bash
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic main.cpp -o main
# or C++20:
g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic main.cpp -o main
```

### CMake (`FetchContent` or `add_subdirectory`)

```cmake
include(FetchContent)
FetchContent_Declare(
    Cask
    GIT_REPOSITORY https://github.com/artdoesstuff/Cask.git
    GIT_TAG main
)
FetchContent_MakeAvailable(Cask)

target_link_libraries(your_target PRIVATE Cask::Cask)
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

    // Atomic save with built-in LZ77 compression & auto directory creation
    cask::SaveOptions opts;
    opts.compress = true;
    opts.create_directories = true;
    cask::save("saves/player.cask", p, opts);

    // Type-checked, CRC-32 verified load
    Player loaded = cask::load<Player>("saves/player.cask");
    std::cout << loaded.name << " (Lv. " << loaded.level << ")\n";
}
```

### Non-Throwing `Result<T>` API

If you prefer explicit error handling without `try`/`catch`:

```cpp
auto res = cask::try_load<Player>("saves/player.cask");
if (!res) {
    std::cerr << "Load failed: " << res.error() << "\n";
} else {
    const Player& player = res.value();
    // use player...
}
```

### Keyed Section Store (`cask::Bundle`)

Store multiple heterogeneous objects in a single file and evolve your save format cleanly over time:

```cpp
cask::Bundle save_file;
save_file.set("player", p);
save_file.set("playtime_sec", 3600.5);
cask::save("slot1.cask", save_file, cask::SaveOptions{true});

// Later — even if newer versions add new keys:
auto loaded_bundle = cask::load<cask::Bundle>("slot1.cask");
Player loaded_p = loaded_bundle.get<Player>("player");
int new_field = loaded_bundle.get_or<int>("prestige_level", 0);
```

### Sequential Stream I/O & Header Inspection

```cpp
std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
cask::save(ss, p, cask::SaveOptions{true});
cask::save(ss, 2026);

Player copy = cask::load<Player>(ss);
int year = cask::load<int>(ss);

// Inspect metadata without knowing T
std::vector<std::uint8_t> bytes = cask::serialize(p, cask::SaveOptions{true});
cask::FileInfo info = cask::inspect(bytes);
std::cout << "Compressed: " << info.compressed
          << ", CRC valid: " << info.checksum_valid
          << ", Stored: " << info.stored_payload_size
          << " / " << info.uncompressed_payload_size << " bytes\n";
```

## Custom Types

Cask gives you three ways to serialize your own types:

### 1. Single-Line Macro (`CASK_STRUCT` / `CASK_EMPTY_STRUCT`)

List each member once (up to 64 fields). Generates both `cask::Serializer<T>` and a portable `cask::TypeTag<T>`:

```cpp
struct Vec3 { float x, y, z; };
CASK_STRUCT(Vec3, x, y, z)

struct Marker {};
CASK_EMPTY_STRUCT(Marker)
```

### 2. Intrusive `serialize(Archive&)` Method

Works with private fields when declared `friend` or public. Use `if constexpr (Archive::is_reading)` / `Archive::is_writing` for post-load invariants or custom migrations:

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

- **Scalars, Bytes & Enums**: `bool`, `std::byte`, `std::monostate`, `char`, `int8_t`..`int64_t`, `uint8_t`..`uint64_t`, `float`, `double`, `enum` / `enum class`, `std::complex<T>`
- **Strings & Paths**: `std::string`, `std::u16string`, `std::u32string`, `std::filesystem::path` (UTF-8, C++17 & C++20)
- **Sequences & Bitsets**: `std::vector<T>` (including `std::vector<bool>` and `std::vector<std::byte>`), `std::array<T, N>`, `std::bitset<N>`, `std::deque<T>`, `std::list<T>`, `std::forward_list<T>`
- **Associative**: `std::map<K, V>`, `std::multimap<K, V>`, `std::unordered_map<K, V>`, `std::unordered_multimap<K, V>`, `std::set<T>`, `std::multiset<T>`, `std::unordered_set<T>`, `std::unordered_multiset<T>`
- **Vocabulary & Ownership**: `std::pair<A, B>`, `std::tuple<Ts...>`, `std::optional<T>`, `std::variant<Ts...>`, `std::unique_ptr<T>` (nullable value semantics), `cask::Bundle`
- **Time**: `std::chrono::duration<Rep, Period>`, `std::chrono::time_point<Clock, Duration>`

## Wire Format Specification (v1)

All multi-byte header fields and primitive values are stored in **Little-Endian** order. Fixed header size is **28 bytes**. Cask v1.1.0 is 100% wire-compatible with v1.0.0.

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

## Building & Running Tests

```bash
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Migrating from SimpleDat

- Replace `#include "SimpleDat.hpp"` with `#include "cask.hpp"` and `SimpleDat::` with `cask::`.
- Replace `SIMPLEDAT_SERIALIZER_BEGIN` / `FIELD_WRITE` / `FIELD_READ` blocks with a single `CASK_STRUCT(MyType, field1, field2)` declaration.
- If a legacy `'SDAT'` file is passed to `cask::load()` or `cask::inspect()`, Cask detects the legacy magic header and throws a `cask::VersionError` noting that the file must be re-saved in Cask v1 format.

## License

MIT. See [LICENSE](LICENSE).
