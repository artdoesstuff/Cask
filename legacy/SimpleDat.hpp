/**
 * @file SimpleDat.hpp
 * @brief SimpleDat v3 — Header-only C++ binary serialization library
 *
 * ┌──────────────────────────────────────────────────────────────────────┐
 * │  WHAT'S NEW IN v3                                                    │
 * │                                                                      │
 * │  💾 Atomic save                                                      │
 * │     Writes to a .tmp file first, then renames atomically.           │
 * │     The original file is NEVER modified unless the write succeeds.  │
 * │     Temp files are cleaned up via RAII on any failure.              │
 * │                                                                      │
 * │  📏 Maximum file size (8 MB)                                        │
 * │     save() rejects payloads that exceed MAX_FILE_BYTES.             │
 * │     load() rejects files that exceed MAX_FILE_BYTES before reading. │
 * │                                                                      │
 * │  🛡️ Defensive container bounds                                       │
 * │     Container element counts are validated against                  │
 * │     MAX_COLLECTION_ELEMENTS (64 M) before any allocation.           │
 * │     String lengths are validated against MAX_STRING_BYTES (8 MB).   │
 * │     Corrupt size fields can no longer exhaust memory.               │
 * └──────────────────────────────────────────────────────────────────────┘
 *
 * ── File Format (v2, unchanged) ─────────────────────────────────────────
 *
 *   Offset  Size  Field
 *   ──────  ────  ────────────────────────────────────────────────────
 *   0       4     Magic: 0x53444154 ('SDAT')
 *   4       2     Format version: 0x0002
 *   6       2     Flags (reserved, 0x0000)
 *   8       4     Type fingerprint (FNV-1a hash of typeid(T).name())
 *   12      4     Payload length in bytes (uint32_t)
 *   16      4     Adler-32 checksum of the payload bytes
 *   20      N     Payload (serialized T)
 *
 *   Total fixed header overhead: 20 bytes.
 *
 * ── Atomic save guarantee ────────────────────────────────────────────────
 *   save("file.dat", data) internally does:
 *     1. Serialize data into memory (validates size limit here)
 *     2. Open "file.dat.tmp" for writing
 *     3. Write header + payload to the .tmp file
 *     4. Flush and close .tmp
 *     5. std::filesystem::rename("file.dat.tmp", "file.dat")
 *
 *   If any step 2–4 fails, the .tmp file is removed and the original
 *   "file.dat" (if it existed) is left completely untouched.
 *   If step 5 (rename) fails, a FileError is thrown and the .tmp file is
 *   removed.
 *
 *   On POSIX systems, rename(2) is guaranteed atomic when src and dst are
 *   on the same filesystem.  On Windows, std::filesystem::rename is also
 *   atomic for same-volume moves on NTFS.
 *
 * ── Endianness ───────────────────────────────────────────────────────────
 *   Native byte order. Ensure reader and writer share the same endianness,
 *   or add a byte-swap shim around write_raw / read_raw.
 *
 * ── GitHub Release Check (optional) ─────────────────────────────────────
 *   #define SIMPLEDAT_ENABLE_VERSION_CHECK before including this header.
 *   Requires curl or wget. Prints to std::cerr if outdated; never throws.
 *
 * ── Extensibility ────────────────────────────────────────────────────────
 *   Specialize SimpleDat::detail::Serializer<T>, or use the
 *   SIMPLEDAT_SERIALIZER_* convenience macros. See bottom of file.
 *
 * ── Compile ──────────────────────────────────────────────────────────────
 *   g++ -std=c++17 -Wall -Wextra your_file.cpp
 *
 * C++17 or newer required. No external dependencies.
 */

#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <typeinfo>
#include <vector>

#ifdef SIMPLEDAT_ENABLE_VERSION_CHECK
#  include <cstdio>
#  include <iostream>
#endif

namespace SimpleDat {

// ════════════════════════════════════════════════════════════════════════════
// § 1  Library version and safety limits
// ════════════════════════════════════════════════════════════════════════════

/** Human-readable library version string, matches GitHub release tag. */
inline constexpr const char* LIBRARY_VERSION = "1.0.0";

/**
 * Maximum allowed size (in bytes) for a complete .dat file (header + payload).
 * Both save() and load() enforce this limit.  8 MiB = 8 * 1024 * 1024 bytes.
 *
 * Override by defining SIMPLEDAT_MAX_FILE_BYTES before including this header:
 *   #define SIMPLEDAT_MAX_FILE_BYTES (64u * 1024u * 1024u)  // 64 MiB
 */
#ifndef SIMPLEDAT_MAX_FILE_BYTES
inline constexpr std::size_t MAX_FILE_BYTES = 8u * 1024u * 1024u;  // 8 MiB
#else
inline constexpr std::size_t MAX_FILE_BYTES = SIMPLEDAT_MAX_FILE_BYTES;
#endif

/**
 * Maximum number of elements that any single container (vector or map)
 * may claim to hold when being deserialized.  This prevents a corrupted
 * 8-byte count field from causing a multi-gigabyte allocation before the
 * inevitable read failure.
 *
 * 64 M elements × 1 byte each = 64 MiB — well above MAX_FILE_BYTES, so
 * a genuine file can never legitimately exceed this.
 */
inline constexpr uint64_t MAX_COLLECTION_ELEMENTS = 64u * 1024u * 1024u;

/**
 * Maximum byte length of a single serialized std::string.
 * Matches MAX_FILE_BYTES — a single string cannot exceed the total file limit.
 */
inline constexpr uint64_t MAX_STRING_BYTES = static_cast<uint64_t>(MAX_FILE_BYTES);

// ════════════════════════════════════════════════════════════════════════════
// § 2  Error hierarchy
// ════════════════════════════════════════════════════════════════════════════

/** Base class for all SimpleDat exceptions. */
class Error : public std::runtime_error {
public:
    explicit Error(const std::string& msg) : std::runtime_error(msg) {}
};

/** File could not be opened, created, or renamed. */
class FileError : public Error {
public:
    explicit FileError(const std::string& msg) : Error(msg) {}
};

/**
 * Stream is corrupt, truncated, oversized, or has an unexpected format.
 * All other data-related errors derive from DataError so a single
 * catch(DataError&) still catches every sub-class.
 */
class DataError : public Error {
public:
    explicit DataError(const std::string& msg) : Error(msg) {}
};

/** File was produced by an incompatible format version. */
class VersionError : public DataError {
public:
    explicit VersionError(const std::string& msg) : DataError(msg) {}
};

/** Stored type fingerprint does not match the requested load type. */
class TypeMismatchError : public DataError {
public:
    explicit TypeMismatchError(const std::string& msg) : DataError(msg) {}
};

/** Adler-32 checksum in the file header does not match the payload. */
class ChecksumError : public DataError {
public:
    explicit ChecksumError(const std::string& msg) : DataError(msg) {}
};

/** File or payload exceeds MAX_FILE_BYTES. */
class SizeError : public DataError {
public:
    explicit SizeError(const std::string& msg) : DataError(msg) {}
};

// ════════════════════════════════════════════════════════════════════════════
// § 3  Internal implementation — detail namespace
// ════════════════════════════════════════════════════════════════════════════

namespace detail {

// ────────────────────────────────────────────────────────────────────────────
// § 3.1  File format constants
// ────────────────────────────────────────────────────────────────────────────

constexpr uint32_t MAGIC          = 0x53444154u;  ///< 'SDAT'
constexpr uint16_t FORMAT_VERSION = 0x0002u;       ///< current on-disk version
constexpr uint16_t FORMAT_V1      = 0x0001u;       ///< legacy v1 (no type ID)
constexpr uint16_t FLAGS_NONE     = 0x0000u;       ///< reserved flags

// Header layout (fields in declaration order):
//   uint32_t magic            4 bytes
//   uint16_t format_version   2 bytes
//   uint16_t flags            2 bytes
//   uint32_t type_fingerprint 4 bytes
//   uint32_t payload_length   4 bytes
//   uint32_t checksum         4 bytes
//                           = 20 bytes total
constexpr std::size_t HEADER_SIZE = 20u;

// ────────────────────────────────────────────────────────────────────────────
// § 3.2  FNV-1a type fingerprint
//
// typeid(T).name() is hashed with FNV-1a 32-bit to produce a compact "type
// tag" stored in every .dat file.  On load the stored tag is compared against
// the expected tag; a mismatch throws TypeMismatchError before any bytes of
// payload are processed.
//
// NOTE: typeid(T).name() is implementation-defined.  The fingerprint is NOT
// portable across different compilers or compilation modes.
// ────────────────────────────────────────────────────────────────────────────

constexpr uint32_t FNV1A_PRIME  = 0x01000193u;
constexpr uint32_t FNV1A_OFFSET = 0x811c9dc5u;

inline uint32_t fnv1a(const char* str) noexcept {
    uint32_t hash = FNV1A_OFFSET;
    for (; *str != '\0'; ++str) {
        hash ^= static_cast<uint32_t>(static_cast<unsigned char>(*str));
        hash *= FNV1A_PRIME;
    }
    return hash;
}

template <typename T>
inline uint32_t type_fingerprint() noexcept {
    return fnv1a(typeid(T).name());
}

// ────────────────────────────────────────────────────────────────────────────
// § 3.3  Adler-32 checksum
// ────────────────────────────────────────────────────────────────────────────

inline uint32_t adler32(const void* data, std::size_t len) noexcept {
    const auto* bytes = reinterpret_cast<const unsigned char*>(data);
    uint32_t a = 1u, b = 0u;
    constexpr uint32_t MOD_ADLER = 65521u;
    for (std::size_t i = 0; i < len; ++i) {
        a = (a + bytes[i]) % MOD_ADLER;
        b = (b + a)        % MOD_ADLER;
    }
    return (b << 16u) | a;
}

// ────────────────────────────────────────────────────────────────────────────
// § 3.4  Low-level raw I/O
// ────────────────────────────────────────────────────────────────────────────

/** Write exactly `n` bytes from `src` to `os`. */
inline void write_raw(std::ostream& os, const void* src, std::size_t n) {
    os.write(reinterpret_cast<const char*>(src), static_cast<std::streamsize>(n));
    if (!os)
        throw DataError("Write failure: stream entered bad state");
}

/** Read exactly `n` bytes from `is` into `dst`. */
inline void read_raw(std::istream& is, void* dst, std::size_t n) {
    is.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(n));
    if (is.gcount() != static_cast<std::streamsize>(n))
        throw DataError(
            "Read failure: unexpected end of data (file truncated or corrupted)");
}

// ────────────────────────────────────────────────────────────────────────────
// § 3.5  Defensive container-count reader
//
// Every container serializer calls this instead of read_raw for the element
// count.  It enforces MAX_COLLECTION_ELEMENTS so that a corrupt 8-byte
// count field (e.g. 0xFFFFFFFFFFFFFFFF) cannot trigger an enormous
// heap allocation or an integer overflow before the subsequent read fails.
//
// For std::string we use read_validated_length() which enforces
// MAX_STRING_BYTES instead.
// ────────────────────────────────────────────────────────────────────────────

/**
 * Read a uint64_t element count and validate it is within bounds.
 *
 * @param is          Source stream.
 * @param context     Short description of the container (for error messages).
 * @returns           The validated count.
 * @throws DataError  If the count exceeds MAX_COLLECTION_ELEMENTS.
 */
inline uint64_t read_validated_count(std::istream& is, const char* context) {
    uint64_t count = 0;
    read_raw(is, &count, sizeof(count));
    if (count > MAX_COLLECTION_ELEMENTS) {
        std::ostringstream oss;
        oss << "Corrupt data: " << context << " claims " << count
            << " elements, which exceeds the safety limit of "
            << MAX_COLLECTION_ELEMENTS
            << ".  The file is likely corrupted.";
        throw DataError(oss.str());
    }
    return count;
}

/**
 * Read a uint64_t byte length for a string and validate it.
 *
 * @throws DataError  If the length exceeds MAX_STRING_BYTES.
 */
inline uint64_t read_validated_length(std::istream& is, const char* context) {
    uint64_t len = 0;
    read_raw(is, &len, sizeof(len));
    if (len > MAX_STRING_BYTES) {
        std::ostringstream oss;
        oss << "Corrupt data: " << context << " claims a length of " << len
            << " bytes, which exceeds the safety limit of "
            << MAX_STRING_BYTES << ".  The file is likely corrupted.";
        throw DataError(oss.str());
    }
    return len;
}

// ────────────────────────────────────────────────────────────────────────────
// § 3.6  Serializer<T> — primary template and specializations
//
// Primary template: trivially-copyable scalars (int, float, bool, …)
// Specializations : std::string, std::vector<T>, std::map<K,V>
//
// ⚡ PERFORMANCE FAST-PATH for vector<T> where T is trivially copyable:
//   A single write_raw / read_raw transfers the entire contiguous buffer
//   in one operation.  std::vector<bool> is excluded (bit-packed, no data()).
// ────────────────────────────────────────────────────────────────────────────

template <typename T, typename = void>
struct Serializer {
    static_assert(
        std::is_trivially_copyable_v<T>,
        "SimpleDat: no serializer defined for this type. "
        "Specialize SimpleDat::detail::Serializer<T> to add support, "
        "or use the SIMPLEDAT_SERIALIZER_* convenience macros.");

    static void write(std::ostream& os, const T& value) {
        write_raw(os, &value, sizeof(T));
    }

    static T read(std::istream& is) {
        // Read into an aligned buffer then memcpy to avoid UB from
        // constructing T before its representation bytes are set.
        alignas(T) unsigned char buf[sizeof(T)];
        read_raw(is, buf, sizeof(T));
        T value;
        std::memcpy(&value, buf, sizeof(T));
        return value;
    }
};

// ── std::string ──────────────────────────────────────────────────────────────
// Format: [uint64_t length][char... bytes]  (no null terminator stored)
template <>
struct Serializer<std::string> {
    static void write(std::ostream& os, const std::string& s) {
        const auto len = static_cast<uint64_t>(s.size());
        write_raw(os, &len, sizeof(len));
        if (len > 0)
            write_raw(os, s.data(), static_cast<std::size_t>(len));
    }

    static std::string read(std::istream& is) {
        // Defensively validate the claimed length before allocating.
        const uint64_t len = read_validated_length(is, "std::string");
        if (len == 0) return {};
        std::string s(static_cast<std::size_t>(len), '\0');
        read_raw(is, s.data(), static_cast<std::size_t>(len));
        return s;
    }
};

// ── std::vector<T> ──────────────────────────────────────────────────────────
// Format: [uint64_t count][T element_0] ... [T element_n-1]
template <typename T>
struct Serializer<std::vector<T>> {
    static void write(std::ostream& os, const std::vector<T>& vec) {
        const auto count = static_cast<uint64_t>(vec.size());
        write_raw(os, &count, sizeof(count));

        // std::vector<bool> is bit-packed with no data() pointer — always
        // use element-wise serialization for it.
        if constexpr (std::is_trivially_copyable_v<T> && !std::is_same_v<T, bool>) {
            // ⚡ Fast path: single bulk write for the entire contiguous buffer.
            if (count > 0)
                write_raw(os, vec.data(), static_cast<std::size_t>(count) * sizeof(T));
        } else {
            for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i)
                Serializer<T>::write(os, static_cast<T>(vec[i]));
        }
    }

    static std::vector<T> read(std::istream& is) {
        // Validate count before any allocation to guard against corrupt files.
        const uint64_t count = read_validated_count(is, "std::vector");
        const auto n = static_cast<std::size_t>(count);
        std::vector<T> vec(n);

        if constexpr (std::is_trivially_copyable_v<T> && !std::is_same_v<T, bool>) {
            // ⚡ Fast path: single bulk read.
            if (n > 0)
                read_raw(is, vec.data(), n * sizeof(T));
        } else {
            for (std::size_t i = 0; i < n; ++i)
                vec[i] = static_cast<T>(Serializer<T>::read(is));
        }
        return vec;
    }
};

// ── std::map<K, V> ──────────────────────────────────────────────────────────
// Format: [uint64_t count][ [K key][V value] ... ]
template <typename K, typename V>
struct Serializer<std::map<K, V>> {
    static void write(std::ostream& os, const std::map<K, V>& m) {
        const auto count = static_cast<uint64_t>(m.size());
        write_raw(os, &count, sizeof(count));
        for (const auto& [key, val] : m) {
            Serializer<K>::write(os, key);
            Serializer<V>::write(os, val);
        }
    }

    static std::map<K, V> read(std::istream& is) {
        // Validate count before entering the element-read loop.
        const uint64_t count = read_validated_count(is, "std::map");
        std::map<K, V> m;
        for (uint64_t i = 0; i < count; ++i) {
            K key = Serializer<K>::read(is);
            V val = Serializer<V>::read(is);
            m.emplace(std::move(key), std::move(val));
        }
        return m;
    }
};

// ────────────────────────────────────────────────────────────────────────────
// § 3.7  In-memory payload serialization helpers
//
// Serializing into an ostringstream first lets us know the exact byte count
// and compute the Adler-32 checksum before writing the file header.  It also
// allows the size limit to be enforced before any file I/O begins.
// ────────────────────────────────────────────────────────────────────────────

template <typename T>
std::string serialize_to_buffer(const T& value) {
    std::ostringstream oss(std::ios::binary);
    Serializer<T>::write(oss, value);
    return oss.str();
}

template <typename T>
T deserialize_from_buffer(const std::string& buf) {
    std::istringstream iss(buf, std::ios::binary);
    return Serializer<T>::read(iss);
}

// ────────────────────────────────────────────────────────────────────────────
// § 3.8  File header write / read
// ────────────────────────────────────────────────────────────────────────────

/** Write the 20-byte v2 header to `os`. */
inline void write_header(std::ostream& os,
                         uint32_t type_fp,
                         const std::string& payload_buf)
{
    const auto payload_len  = static_cast<uint32_t>(payload_buf.size());
    const uint32_t checksum = adler32(payload_buf.data(), payload_buf.size());

    write_raw(os, &MAGIC,          sizeof(MAGIC));
    write_raw(os, &FORMAT_VERSION, sizeof(FORMAT_VERSION));
    write_raw(os, &FLAGS_NONE,     sizeof(FLAGS_NONE));
    write_raw(os, &type_fp,        sizeof(type_fp));
    write_raw(os, &payload_len,    sizeof(payload_len));
    write_raw(os, &checksum,       sizeof(checksum));
}

/**
 * Read and validate the 20-byte v2 header from `is`.
 *
 * @throws VersionError       Bad magic, v1 file, or unknown version.
 * @throws TypeMismatchError  Stored fingerprint != expected.
 */
inline void read_header(std::istream& is,
                        uint32_t expected_type_fp,
                        uint32_t& out_payload_len,
                        uint32_t& out_checksum)
{
    // ── Magic ─────────────────────────────────────────────────────────────
    uint32_t magic = 0;
    read_raw(is, &magic, sizeof(magic));
    if (magic != MAGIC) {
        std::ostringstream oss;
        oss << "Invalid file: magic number mismatch (got 0x" << std::hex << magic
            << ").  The file was not created by SimpleDat or is corrupted.";
        throw VersionError(oss.str());
    }

    // ── Format version ────────────────────────────────────────────────────
    uint16_t fmt_version = 0;
    read_raw(is, &fmt_version, sizeof(fmt_version));

    if (fmt_version == FORMAT_V1)
        throw VersionError(
            "File was written by SimpleDat v1 (format 0x0001).  "
            "Re-save the file with SimpleDat v2/v3 to enable type-safety and "
            "checksum features.  The payload layout is identical; just call "
            "save() again after upgrading.");

    if (fmt_version != FORMAT_VERSION) {
        std::ostringstream oss;
        oss << "Unsupported file format version 0x" << std::hex << fmt_version
            << " (this library supports 0x" << FORMAT_VERSION << ").";
        throw VersionError(oss.str());
    }

    // ── Flags (reserved, ignored on read) ────────────────────────────────
    uint16_t flags = 0;
    read_raw(is, &flags, sizeof(flags));

    // ── Type fingerprint ─────────────────────────────────────────────────
    uint32_t stored_fp = 0;
    read_raw(is, &stored_fp, sizeof(stored_fp));
    if (stored_fp != expected_type_fp) {
        std::ostringstream oss;
        oss << "Type mismatch: file contains type fingerprint 0x"
            << std::hex << stored_fp
            << " but load<T> expects fingerprint 0x" << expected_type_fp
            << ".  You are probably loading the file with the wrong type "
               "parameter (e.g. saved int but loading float).";
        throw TypeMismatchError(oss.str());
    }

    // ── Payload metadata ─────────────────────────────────────────────────
    read_raw(is, &out_payload_len, sizeof(out_payload_len));
    read_raw(is, &out_checksum,    sizeof(out_checksum));
}

// ────────────────────────────────────────────────────────────────────────────
// § 3.9  Atomic save infrastructure
//
// RAII guard that manages the lifecycle of a temporary write file.
//
// Usage pattern:
//   TempFileGuard guard(destination_path);  // computes .tmp path, opens file
//   // ... write to guard.stream() ...
//   guard.stream().flush();
//   guard.commit();                         // renames .tmp → destination
//   // If commit() is never called, the destructor deletes the .tmp file.
//
// Guarantee matrix:
//   Scenario                          Original file    Temp file
//   ─────────────────────────────     ─────────────    ─────────
//   guard constructed, write fails    UNTOUCHED        DELETED (dtor)
//   write OK, commit() throws         UNTOUCHED        DELETED (dtor)
//   commit() succeeds                 REPLACED         gone (renamed)
// ────────────────────────────────────────────────────────────────────────────

class TempFileGuard {
public:
    /**
     * @param dest_path  Final destination path (e.g. "data/save.dat").
     *
     * Computes tmp_path_ = dest_path + ".tmp", opens it for binary writing.
     * @throws FileError if the temp file cannot be opened.
     */
    explicit TempFileGuard(const std::string& dest_path)
        : dest_path_(dest_path)
        , tmp_path_ (dest_path + ".tmp")
        , committed_(false)
    {
        stream_.open(tmp_path_, std::ios::binary | std::ios::trunc);
        if (!stream_) {
            throw FileError(
                "Cannot open temporary file for writing: " + tmp_path_ +
                "  (check directory permissions)");
        }
    }

    /** Non-copyable, non-movable — owns a unique file resource. */
    TempFileGuard(const TempFileGuard&)            = delete;
    TempFileGuard& operator=(const TempFileGuard&) = delete;

    /**
     * Destructor.  If commit() was never called (due to an exception or
     * early return), remove the temporary file so it does not litter the
     * filesystem.  Errors from remove() are silently swallowed — we are
     * already in a failure path and must not throw from a destructor.
     */
    ~TempFileGuard() noexcept {
        if (!committed_) {
            stream_.close();  // close before removing (required on Windows)
            std::error_code ec;
            std::filesystem::remove(tmp_path_, ec);
            // ec is intentionally ignored — we must not throw here.
        }
    }

    /** Access the underlying output stream for writing. */
    std::ofstream& stream() noexcept { return stream_; }

    /**
     * Flush, close, and atomically rename the temporary file to the
     * destination path.
     *
     * After a successful call the TempFileGuard destructor will not attempt
     * to delete the (now-renamed) temp file.
     *
     * @throws DataError  If flush/close fails (stream bad-state).
     * @throws FileError  If the rename fails (e.g. cross-device move).
     */
    void commit() {
        // Ensure all buffered bytes reach the OS page cache.
        stream_.flush();
        if (!stream_) {
            // Stream went bad during flush — destructor will clean up .tmp.
            throw DataError(
                "Write failure while flushing temporary file: " + tmp_path_);
        }
        stream_.close();

        // Atomically replace the destination with the fully-written temp file.
        std::error_code ec;
        std::filesystem::rename(tmp_path_, dest_path_, ec);
        if (ec) {
            // Rename failed — clean up the temp file ourselves since the
            // destructor won't do it (we have not set committed_ = true).
            std::error_code ignore;
            std::filesystem::remove(tmp_path_, ignore);
            throw FileError(
                "Atomic rename failed: " + tmp_path_ + " → " + dest_path_ +
                ".  " + ec.message() +
                "  (The original file, if any, is untouched.)");
        }

        committed_ = true;
    }

    /** Return the temporary file path (useful for diagnostics). */
    const std::string& tmp_path()  const noexcept { return tmp_path_;  }
    /** Return the destination file path. */
    const std::string& dest_path() const noexcept { return dest_path_; }

private:
    std::string   dest_path_;
    std::string   tmp_path_;
    std::ofstream stream_;
    bool          committed_;
};

} // namespace detail

// ════════════════════════════════════════════════════════════════════════════
// § 4  Optional GitHub release check
// ════════════════════════════════════════════════════════════════════════════

#ifdef SIMPLEDAT_ENABLE_VERSION_CHECK

namespace detail {

inline std::string run_command(const std::string& cmd,
                               std::size_t max_bytes = 4096) noexcept {
    try {
#if defined(_WIN32)
        FILE* pipe = _popen(cmd.c_str(), "r");
#else
        FILE* pipe = popen(cmd.c_str(), "r");  // NOLINT(cert-env33-c)
#endif
        if (!pipe) return {};
        std::string result(max_bytes, '\0');
        const auto n = std::fread(result.data(), 1, max_bytes, pipe);
#if defined(_WIN32)
        _pclose(pipe);
#else
        pclose(pipe);
#endif
        result.resize(n);
        return result;
    } catch (...) {
        return {};
    }
}

inline std::string parse_tag_name(const std::string& json) noexcept {
    try {
        const std::string key = "\"tag_name\"";
        auto pos = json.find(key);
        if (pos == std::string::npos) return {};
        pos += key.size();
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == ':'))
            ++pos;
        if (pos >= json.size() || json[pos] != '"') return {};
        ++pos;
        const auto end = json.find('"', pos);
        if (end == std::string::npos) return {};
        return json.substr(pos, end - pos);
    } catch (...) {
        return {};
    }
}

} // namespace detail

/**
 * @brief Query GitHub for the latest SimpleDat release and warn if outdated.
 * Never throws.  Only available when SIMPLEDAT_ENABLE_VERSION_CHECK is defined.
 */
inline void check_for_updates() noexcept {
    try {
        const std::string api_url =
            "https://api.github.com/repos/artdoesstuff/SimplyDatEasy/releases/latest";
        const std::string curl_cmd =
            "curl -s --max-time 3 "
            "-H \"Accept: application/vnd.github+json\" "
            "\"" + api_url + "\" 2>/dev/null";
        const std::string wget_cmd =
            "wget -q -O- --timeout=3 \"" + api_url + "\" 2>/dev/null";

        std::string response = detail::run_command(curl_cmd);
        if (response.empty()) response = detail::run_command(wget_cmd);
        if (response.empty()) return;

        const std::string latest_tag = detail::parse_tag_name(response);
        if (latest_tag.empty()) return;

        const std::string latest_ver =
            (!latest_tag.empty() && latest_tag[0] == 'v')
                ? latest_tag.substr(1)
                : latest_tag;

        if (latest_ver != LIBRARY_VERSION) {
            std::cerr
                << "[SimpleDat] Update available: " << latest_tag
                << "  (you have v" << LIBRARY_VERSION << ").\n"
                << "            https://github.com/artdoesstuff/SimplyDatEasy\n";
        }
    } catch (...) {}
}

#endif // SIMPLEDAT_ENABLE_VERSION_CHECK

// ════════════════════════════════════════════════════════════════════════════
// § 5  Public API — save() and load()
// ════════════════════════════════════════════════════════════════════════════

/**
 * @brief Atomically serialize `data` and write it to `filename`.
 *
 * Safety guarantees (v3):
 *   • If the serialized size exceeds MAX_FILE_BYTES, a SizeError is thrown
 *     before any I/O is attempted — the original file is untouched.
 *   • The write is first directed to `filename + ".tmp"`.  Only after a
 *     successful flush is the temp file renamed to `filename`.
 *   • If any step fails, the .tmp file is removed and `filename` is
 *     left in whatever state it was before the call.
 *
 * @tparam T         Any type supported by SimpleDat::detail::Serializer<T>.
 * @param  filename  Destination path; created or atomically replaced.
 * @param  data      Value to serialize.
 *
 * @throws SizeError   Serialized payload exceeds MAX_FILE_BYTES.
 * @throws FileError   Temp file cannot be opened, or rename fails.
 * @throws DataError   A write operation fails mid-way.
 */
template <typename T>
void save(const std::string& filename, const T& data) {
    // ── Step 1: Serialize into memory ─────────────────────────────────────
    // This is done before any file I/O.  If the data is oversized we throw
    // here without touching the filesystem at all.
    const std::string payload = detail::serialize_to_buffer(data);

    // ── Step 2: Enforce size limit ────────────────────────────────────────
    // Total file size = HEADER_SIZE + payload.  We check payload against
    // MAX_FILE_BYTES - HEADER_SIZE so that the check is conservative and
    // ensures the complete written file never exceeds MAX_FILE_BYTES.
    const std::size_t total_size = detail::HEADER_SIZE + payload.size();
    if (total_size > MAX_FILE_BYTES) {
        std::ostringstream oss;
        oss << "Data too large: serialized size is " << total_size
            << " bytes, which exceeds the limit of " << MAX_FILE_BYTES
            << " bytes (" << (MAX_FILE_BYTES / (1024u * 1024u)) << " MiB).  "
            << "Reduce the data or increase SIMPLEDAT_MAX_FILE_BYTES.";
        throw SizeError(oss.str());
    }

    // ── Steps 3–5: Atomic write via TempFileGuard ─────────────────────────
    //
    // TempFileGuard opens "filename.tmp" in its constructor.
    // On any exception before commit(), its destructor deletes the .tmp file.
    // commit() flushes, closes, and renames .tmp → filename.
    detail::TempFileGuard guard(filename);

    detail::write_header(guard.stream(),
                         detail::type_fingerprint<T>(),
                         payload);

    if (!payload.empty())
        detail::write_raw(guard.stream(), payload.data(), payload.size());

    // commit() flushes, closes, and atomically renames .tmp → filename.
    // If this throws, the guard destructor will clean up .tmp.
    guard.commit();
}

/**
 * @brief Load and deserialize a value of type `T` from `filename`.
 *
 * Safety guarantees (v3):
 *   • File size is checked against MAX_FILE_BYTES before any header is read.
 *   • Container element counts and string lengths are validated against
 *     conservative limits to prevent corrupt data from causing huge allocations.
 *
 * Three layers of header validation before payload is touched:
 *   1. Magic + format version  →  VersionError
 *   2. Type fingerprint        →  TypeMismatchError
 *   3. Adler-32 checksum       →  ChecksumError
 *
 * @tparam T         Any type supported by SimpleDat::detail::Serializer<T>.
 * @param  filename  Path to an existing .dat file.
 * @return Deserialized value of type T.
 *
 * @throws FileError          Cannot open the file.
 * @throws SizeError          File exceeds MAX_FILE_BYTES.
 * @throws VersionError       Bad magic / incompatible format version.
 * @throws TypeMismatchError  Saved type ≠ requested type.
 * @throws ChecksumError      Payload bytes don't match stored checksum.
 * @throws DataError          Truncated data, corrupt container size, etc.
 */
template <typename T>
T load(const std::string& filename) {
    // ── Step 1: File-size pre-check ───────────────────────────────────────
    // Check file size before opening to avoid streaming a multi-GB corrupt
    // file into memory.  std::filesystem::file_size is non-throwing via ec.
    {
        std::error_code ec;
        const auto fsize = std::filesystem::file_size(filename, ec);
        if (ec) {
            // file_size() failed — likely the file does not exist.
            throw FileError("Cannot open file for reading: " + filename +
                            "  (" + ec.message() + ")");
        }
        if (fsize > static_cast<std::uintmax_t>(MAX_FILE_BYTES)) {
            std::ostringstream oss;
            oss << "File too large: \"" << filename << "\" is " << fsize
                << " bytes, which exceeds the limit of " << MAX_FILE_BYTES
                << " bytes (" << (MAX_FILE_BYTES / (1024u * 1024u)) << " MiB).";
            throw SizeError(oss.str());
        }
    }

    // ── Step 2: Open and read ─────────────────────────────────────────────
    std::ifstream ifs(filename, std::ios::binary);
    if (!ifs)
        throw FileError("Cannot open file for reading: " + filename);

    uint32_t payload_len     = 0;
    uint32_t stored_checksum = 0;
    detail::read_header(ifs,
                        detail::type_fingerprint<T>(),
                        payload_len,
                        stored_checksum);

    // ── Step 3: Validate payload length from header ───────────────────────
    // The payload_len stored in the header must fit within our size budget.
    if (static_cast<std::size_t>(payload_len) + detail::HEADER_SIZE > MAX_FILE_BYTES) {
        std::ostringstream oss;
        oss << "Header claims payload length " << payload_len
            << " bytes, which would exceed the size limit of "
            << MAX_FILE_BYTES << " bytes.  The file is likely corrupted.";
        throw SizeError(oss.str());
    }

    // ── Step 4: Read payload ──────────────────────────────────────────────
    std::string payload(static_cast<std::size_t>(payload_len), '\0');
    if (payload_len > 0)
        detail::read_raw(ifs, payload.data(),
                         static_cast<std::size_t>(payload_len));

    // ── Step 5: Verify Adler-32 checksum ─────────────────────────────────
    const uint32_t computed = detail::adler32(payload.data(), payload.size());
    if (computed != stored_checksum) {
        std::ostringstream oss;
        oss << "Checksum mismatch in \"" << filename
            << "\": stored=0x" << std::hex << stored_checksum
            << " computed=0x" << computed
            << ".  The file is corrupted or was partially written.";
        throw ChecksumError(oss.str());
    }

    // ── Step 6: Deserialize ───────────────────────────────────────────────
    return detail::deserialize_from_buffer<T>(payload);
}

} // namespace SimpleDat

// ════════════════════════════════════════════════════════════════════════════
// § 6  Extensibility — Custom type serialization
// ════════════════════════════════════════════════════════════════════════════
/**
 * OPTION A — Full manual specialization:
 *
 *   struct Point { int x; int y; };
 *
 *   template <>
 *   struct SimpleDat::detail::Serializer<Point> {
 *       static void write(std::ostream& os, const Point& p) {
 *           SimpleDat::detail::Serializer<int>::write(os, p.x);
 *           SimpleDat::detail::Serializer<int>::write(os, p.y);
 *       }
 *       static Point read(std::istream& is) {
 *           Point p;
 *           p.x = SimpleDat::detail::Serializer<int>::read(is);
 *           p.y = SimpleDat::detail::Serializer<int>::read(is);
 *           return p;
 *       }
 *   };
 *
 * OPTION B — Convenience macros:
 *
 *   SIMPLEDAT_SERIALIZER_BEGIN(Point)
 *       SIMPLEDAT_FIELD_WRITE(x)
 *       SIMPLEDAT_FIELD_WRITE(y)
 *   SIMPLEDAT_SERIALIZER_END(Point)
 *       SIMPLEDAT_FIELD_READ(x)
 *       SIMPLEDAT_FIELD_READ(y)
 *   SIMPLEDAT_READ_END()
 */

#define SIMPLEDAT_SERIALIZER_BEGIN(TYPE)                                       \
    template <>                                                                \
    struct SimpleDat::detail::Serializer<TYPE> {                               \
        static void write(std::ostream& _sd_os, const TYPE& _sd_v) {

#define SIMPLEDAT_FIELD_WRITE(FIELD)                                           \
            SimpleDat::detail::Serializer<                                     \
                std::decay_t<decltype(_sd_v.FIELD)>>::write(_sd_os, _sd_v.FIELD);

#define SIMPLEDAT_SERIALIZER_END(TYPE)                                         \
        }                                                                      \
        static TYPE read(std::istream& _sd_is) {                               \
            TYPE _sd_r{};

#define SIMPLEDAT_FIELD_READ(FIELD)                                            \
            _sd_r.FIELD = SimpleDat::detail::Serializer<                       \
                std::decay_t<decltype(_sd_r.FIELD)>>::read(_sd_is);

#define SIMPLEDAT_READ_END()                                                   \
            return _sd_r;                                                      \
        }                                                                      \
    };
