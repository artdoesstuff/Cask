# Changelog

All notable changes to Cask are documented in this file.

## [1.1.0] - 2026-12-11

100% wire-compatible with Cask v1.0.0 (`FORMAT_VERSION = 0x0001`).

### Fixed
- **C++20 `std::filesystem::path` compilation**: Fixed `Serializer<std::filesystem::path>` when `char8_t` is enabled (`-std=c++20`), eliminating the `std::u8string` conversion error and deprecated `std::filesystem::u8path` usage.
- **Trailing newline at EOF**: Fixed missing trailing newline in `cask.hpp` that triggered `-Werror` with macro continuations under strict compiler flags.
- **Recursive struct `TypeTag` stack overflow**: Added a `thread_local` recursion guard in `TypeTag` hashing so self-referential types (e.g., `struct Node { std::vector<Node> children; }` or `std::unique_ptr<Node>`) hash deterministically without infinite recursion.

### Added
- **Keyed Section Store (`cask::Bundle`)**: Heterogeneously typed key-value container storing self-describing Cask frames (`set`, `get`, `try_get`, `get_or`, `has`, `remove`, `keys`, `inspect`, `try_inspect`) for multi-object saves and forward/backward-compatible schema evolution.
- **Stream I/O API**: `cask::save(std::ostream&, ...)`, `cask::load<T>(std::istream&)`, `cask::inspect(std::istream&)`, and matching `try_*` overloads supporting sequential multi-frame streams.
- **Expanded C++17 STL Support**: `std::byte`, `std::monostate`, `std::bitset<N>`, `std::complex<T>`, `std::u16string`, `std::u32string`, `std::forward_list<T>`, `std::multiset<T>`, `std::multimap<K, V>`, `std::unordered_multiset<T>`, `std::unordered_multimap<K, V>`, and `std::unique_ptr<T>` (with nesting-depth protection for recursive trees).
- **Bulk LE Fast-Path for `std::array<T, N>` & `std::vector<std::byte>`**: Matches `std::vector<T>` bulk memcpy performance on little-endian hosts.
- **Intrusive Archive Introspection**: Added `Archive::is_writing`, `Archive::is_reading`, and `Archive::is_hashing` constexpr flags for conditional logic inside `serialize(Archive&)`.
- **Extended Struct Macros**: Expanded `CASK_STRUCT` from 32 up to **64 fields**, added `CASK_EMPTY_STRUCT(Type)` for marker/tag structs, and added `cask::type_fingerprint<T>()`.
- **Symmetric `try_inspect` Overloads**: Added raw buffer and `std::vector<std::uint8_t>` overloads alongside `std::filesystem::path` and `std::istream&`.
- **Optional Auto-Directory Creation**: Added `SaveOptions::create_directories` for automatically creating missing parent directories during `cask::save`.
- **Hash-Chain LZ77 Compression**: Upgraded the built-in LZ77 encoder to a 4-entry hash chain for better compression ratios while remaining 100% compatible with the v1.0.0 wire format.
- **Repository Infrastructure**: Added `CMakeLists.txt` (`Cask::Cask` interface target), comprehensive unit & corruption test suite (`tests/test_cask.cpp`), runnable example (`examples/basic_usage.cpp`), and GitHub Actions CI (`.github/workflows/ci.yml`).

## [1.0.0] - 2026-12-04

- Initial release of Cask, rebranded and rebuilt from `SimpleDat.hpp`.
- Explicit Little-Endian wire format, RTTI-free 64-bit FNV-1a type fingerprints, CRC-32 integrity checks, built-in LZ77 compression, non-throwing `Result<T>` API, header inspection, and race-free atomic saves.
