# SimpleDat

**SimpleDat** is a header-only C++17 library for binary serialization and deserialization. It is designed to provide a straightforward, type-safe way to persist structured data, with an emphasis on reliability and minimal integration overhead.

The library supports standard types, nested containers, and user-defined types, while enforcing safeguards such as atomic writes, file size limits, and data validation.

---

## Overview

SimpleDat provides a minimal API for saving and loading data:

```cpp
SimpleDat::save("file.dat", data);
auto data = SimpleDat::load<T>("file.dat");
```

Internally, it uses a deterministic binary format with explicit serialization logic, allowing consistent round-trip behavior and extensibility through templates.

---

## Features

* Header-only (single `SimpleDat.hpp`)
* No external dependencies
* C++17 compatible
* Binary serialization format
* Type validation on load
* Support for:

  * Primitive types
  * `std::string`
  * `std::vector`
  * `std::map`
  * Arbitrary nesting of supported types
* Custom type support via specialization
* File format versioning
* Corruption and truncation detection
* Atomic save operations
* Maximum file size enforcement (8 MB)

---

## Installation

Copy `SimpleDat.hpp` into your project and include it:

```cpp
#include "SimpleDat.hpp"
```

No build system configuration or linking is required.

---

## Usage

### Saving

```cpp
int value = 42;
SimpleDat::save("save.dat", value);
```

### Loading

```cpp
int value = SimpleDat::load<int>("save.dat");
```

The type used in `load<T>` must match the type originally saved. Mismatches are detected and reported.

---

## Supported Types

The library supports:

* Fundamental types (`int`, `float`, `double`, `bool`, etc.)
* `std::string` (including embedded null bytes)
* `std::vector<T>`
* `std::map<K, V>`

These can be freely composed:

```cpp
std::map<std::string, std::vector<int>> data;
SimpleDat::save("data.dat", data);

auto loaded = SimpleDat::load<decltype(data)>("data.dat");
```

---

## Custom Serialization

To support user-defined types, specialize `SimpleDat::detail::Serializer<T>`.

Example:

```cpp
struct Player {
    int level;
    float health;
};

template <>
struct SimpleDat::detail::Serializer<Player> {
    static void write(std::ostream& os, const Player& p) {
        SimpleDat::detail::Serializer<int>::write(os, p.level);
        SimpleDat::detail::Serializer<float>::write(os, p.health);
    }

    static Player read(std::istream& is) {
        Player p;
        p.level = SimpleDat::detail::Serializer<int>::read(is);
        p.health = SimpleDat::detail::Serializer<float>::read(is);
        return p;
    }
};
```

---

## Error Handling

SimpleDat uses exceptions:

* `SimpleDat::FileError`
  Thrown for file access and filesystem-related issues.

* `SimpleDat::DataError`
  Thrown for invalid data, type mismatches, or corrupted files.

---

# Documentation

## File Format

Each `.dat` file written by SimpleDat follows a structured binary layout:

```
[Header]
  - Magic number (identifier)
  - Format version
  - Type identifier

[Payload]
  - Serialized data
```

### Magic Number

A fixed value used to identify valid SimpleDat files. This allows early rejection of unrelated or corrupted files.

### Version

Indicates the file format version. Used to detect incompatibilities between different versions of the library.

### Type Identifier

A string or hash representing the serialized type. This is used to enforce type safety during loading.

---

## Serialization Model

Serialization is performed recursively using template specialization.

* Primitive types are written directly
* Containers serialize their size followed by elements
* Custom types define their own serialization logic

Example for a vector:

```
[size][element 0][element 1]...[element N]
```

---

## Type Safety

When saving data, the library records a type identifier. During loading:

1. The stored type is read from the file
2. It is compared against the requested type `T`
3. A mismatch results in a `DataError`

This prevents undefined behavior from incorrect deserialization.

---

## Atomic Save Behavior

To prevent corruption during writes, all save operations follow this process:

1. Data is written to a temporary file:

   ```
   file.dat.tmp
   ```
2. The write is completed and validated
3. The temporary file replaces the target file using a filesystem rename

If any step fails:

* The original file remains unchanged
* An exception is thrown

---

## File Size Limit

SimpleDat enforces a maximum file size of **8 MB**.

* During save:

  * Writing is aborted if the size limit is exceeded
* During load:

  * Files larger than 8 MB are rejected immediately

This protects against excessive memory usage and malformed data.

---

## Data Validation

The library performs multiple checks during deserialization:

* Header validation (magic number and version)
* Type identifier verification
* Bounds checking for container sizes
* Detection of truncated streams

Invalid data results in a `DataError`.

---

## Extensibility

All serialization logic is routed through:

```cpp
SimpleDat::detail::Serializer<T>
```

This allows:

* Full control over how a type is serialized
* Compatibility with nested containers
* Reuse of existing serializers for member fields

---

## Limitations

* Binary format is not guaranteed to be portable across:

  * Different endianness
  * Different compiler implementations
* Type identifiers may vary between compilers
* No built-in schema migration (should be handled at application level)
* No compression or streaming support

---

## Intended Use

SimpleDat is intended for:

* Game save systems
* Local data persistence
* Structured binary storage with moderate size constraints

It is not intended for:

* Network protocols
* Cross-platform data interchange
* Large-scale data storage
