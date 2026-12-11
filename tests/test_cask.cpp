#include "cask.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_tests_passed = 0;

#define CHECK(cond)                                                                           \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__ << ": " #cond << "\n";     \
            std::exit(1);                                                                     \
        }                                                                                     \
    } while (0)

#define CHECK_THROWS(expr, ExcType)                                                           \
    do {                                                                                      \
        bool caught = false;                                                                  \
        try {                                                                                 \
            (void)(expr);                                                                     \
        } catch (const ExcType&) {                                                            \
            caught = true;                                                                    \
        } catch (const std::exception& e) {                                                   \
            std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__                            \
                      << ": expected " #ExcType ", got: " << e.what() << "\n";                \
            std::exit(1);                                                                     \
        }                                                                                     \
        if (!caught) {                                                                        \
            std::cerr << "FAIL at " << __FILE__ << ":" << __LINE__                            \
                      << ": expected exception " #ExcType " was not thrown\n";                \
            std::exit(1);                                                                     \
        }                                                                                     \
    } while (0)

enum class Color : std::uint16_t { Red = 1, Green = 2, Blue = 3 };

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
};

struct EmptyTag {
    bool operator==(const EmptyTag&) const { return true; }
};

struct BigStruct40 {
    int f01{}, f02{}, f03{}, f04{}, f05{}, f06{}, f07{}, f08{}, f09{}, f10{};
    int f11{}, f12{}, f13{}, f14{}, f15{}, f16{}, f17{}, f18{}, f19{}, f20{};
    int f21{}, f22{}, f23{}, f24{}, f25{}, f26{}, f27{}, f28{}, f29{}, f30{};
    int f31{}, f32{}, f33{}, f34{}, f35{}, f36{}, f37{}, f38{}, f39{}, f40{};
};

struct TreeNode {
    int value = 0;
    std::unique_ptr<TreeNode> left;
    std::unique_ptr<TreeNode> right;
};

struct IntrusiveRecord {
    std::string tag;
    int raw_value = 0;
    int derived_doubled = 0;  // recomputed on load using Archive::is_reading

    template <typename Archive>
    void serialize(Archive& ar) {
        ar(tag, raw_value);
        if constexpr (Archive::is_reading) {
            derived_doubled = raw_value * 2;
        }
    }
};

} // namespace

CASK_STRUCT(Vec3, x, y, z)
CASK_EMPTY_STRUCT(EmptyTag)
CASK_STRUCT(BigStruct40,
            f01, f02, f03, f04, f05, f06, f07, f08, f09, f10,
            f11, f12, f13, f14, f15, f16, f17, f18, f19, f20,
            f21, f22, f23, f24, f25, f26, f27, f28, f29, f30,
            f31, f32, f33, f34, f35, f36, f37, f38, f39, f40)
CASK_STRUCT(TreeNode, value, left, right)

namespace {

template <typename T>
T roundtrip(const T& v, cask::SaveOptions opts = {}) {
    const auto bytes = cask::serialize(v, opts);
    return cask::deserialize<T>(bytes);
}

void test_scalars_and_enums() {
    CHECK(roundtrip(true) == true);
    CHECK(roundtrip(false) == false);
    CHECK(roundtrip(std::byte{0xAB}) == std::byte{0xAB});
    CHECK(roundtrip(std::int8_t{-128}) == -128);
    CHECK(roundtrip(std::uint8_t{255}) == 255u);
    CHECK(roundtrip(std::int16_t{-32768}) == -32768);
    CHECK(roundtrip(std::uint16_t{65535}) == 65535u);
    CHECK(roundtrip(std::int32_t{-123456789}) == -123456789);
    CHECK(roundtrip(std::uint32_t{0xDEADBEEFu}) == 0xDEADBEEFu);
    CHECK(roundtrip(std::int64_t{-9000000000000000000LL}) == -9000000000000000000LL);
    CHECK(roundtrip(std::uint64_t{0xCAFEBABE12345678ULL}) == 0xCAFEBABE12345678ULL);
    CHECK(roundtrip(3.1415926f) == 3.1415926f);
    CHECK(roundtrip(-2.718281828459045) == -2.718281828459045);
    CHECK(roundtrip(Color::Blue) == Color::Blue);
    CHECK(std::isnan(roundtrip(std::numeric_limits<double>::quiet_NaN())));
    ++g_tests_passed;
}

void test_strings_and_paths() {
    CHECK(roundtrip(std::string("")) == "");
    CHECK(roundtrip(std::string("Hello, Cask! \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E")) ==
          "Hello, Cask! \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E");
    CHECK(roundtrip(std::u16string(u"UTF-16 \u3042\u3044")) == u"UTF-16 \u3042\u3044");
    CHECK(roundtrip(std::u32string(U"UTF-32 \U0001F3B5")) == U"UTF-32 \U0001F3B5");

    const std::filesystem::path p = std::filesystem::path("saves") / "slot_1" / "player.cask";
    CHECK(roundtrip(p) == p);
    ++g_tests_passed;
}

void test_stl_containers() {
    // vector (arithmetic fast-path, std::byte fast-path, bool, complex)
    const std::vector<int> vi{1, 2, 3, -4, 5};
    CHECK(roundtrip(vi) == vi);

    const std::vector<std::byte> vb{std::byte{0x01}, std::byte{0xFF}, std::byte{0x42}};
    CHECK(roundtrip(vb) == vb);

    const std::vector<bool> vbool{true, false, true, true, false};
    CHECK(roundtrip(vbool) == vbool);

    // array (fast-path & struct)
    const std::array<double, 4> ad{1.5, -2.5, 3.5, 4.5};
    CHECK(roundtrip(ad) == ad);

    const std::array<Vec3, 2> av{Vec3{1.0f, 2.0f, 3.0f}, Vec3{4.0f, 5.0f, 6.0f}};
    CHECK(roundtrip(av) == av);

    // bitset (both byte-aligned and non-byte-aligned sizes)
    std::bitset<13> bs13;
    bs13.set(0);
    bs13.set(5);
    bs13.set(12);
    CHECK(roundtrip(bs13) == bs13);

    std::bitset<64> bs64(0xF00DCAFE12345678ULL);
    CHECK(roundtrip(bs64) == bs64);

    // complex
    const std::complex<double> cx(3.25, -7.5);
    CHECK(roundtrip(cx) == cx);

    // deque, list, forward_list
    const std::deque<std::string> deq{"alpha", "beta", "gamma"};
    CHECK(roundtrip(deq) == deq);

    const std::list<int> lst{10, 20, 30};
    CHECK(roundtrip(lst) == lst);

    const std::forward_list<std::string> flst{"first", "second", "third"};
    CHECK(roundtrip(flst) == flst);

    // associative & unordered containers (including multi-*)
    const std::map<std::string, int> mp{{"a", 1}, {"b", 2}};
    CHECK(roundtrip(mp) == mp);

    const std::multimap<std::string, int> mmp{{"a", 1}, {"a", 2}, {"b", 3}};
    CHECK(roundtrip(mmp) == mmp);

    const std::unordered_map<std::string, int> ump{{"x", 10}, {"y", 20}};
    CHECK(roundtrip(ump) == ump);

    const std::unordered_multimap<std::string, int> ummp{{"k", 1}, {"k", 2}, {"z", 9}};
    const auto ummp_rt = roundtrip(ummp);
    CHECK(ummp_rt.size() == 3u && ummp_rt.count("k") == 2u && ummp_rt.count("z") == 1u);

    const std::set<int> st{3, 1, 2};
    CHECK(roundtrip(st) == st);

    const std::multiset<int> mst{1, 1, 2, 3, 3, 3};
    CHECK(roundtrip(mst) == mst);

    const std::unordered_set<std::string> ust{"one", "two"};
    CHECK(roundtrip(ust) == ust);

    const std::unordered_multiset<int> umst{5, 5, 7};
    const auto umst_rt = roundtrip(umst);
    CHECK(umst_rt.size() == 3u && umst_rt.count(5) == 2u && umst_rt.count(7) == 1u);

    // pair, tuple, optional, variant + monostate, chrono
    const std::pair<std::string, double> pr{"pi", 3.14};
    CHECK(roundtrip(pr) == pr);

    const std::tuple<int, std::string, bool> tup{7, "seven", true};
    CHECK(roundtrip(tup) == tup);

    const std::optional<int> opt_some = 99;
    const std::optional<int> opt_none = std::nullopt;
    CHECK(roundtrip(opt_some) == opt_some);
    CHECK(roundtrip(opt_none) == opt_none);

    using Var = std::variant<std::monostate, int, std::string>;
    CHECK(std::holds_alternative<std::monostate>(roundtrip(Var{std::monostate{}})));
    CHECK(std::get<int>(roundtrip(Var{42})) == 42);
    CHECK(std::get<std::string>(roundtrip(Var{std::string("variant")})) == "variant");

    const std::vector<std::monostate> vm(5);
    CHECK(roundtrip(vm).size() == 5u);

    const auto dur = std::chrono::milliseconds(123456);
    CHECK(roundtrip(dur) == dur);

    const auto now = std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now());
    CHECK(roundtrip(now) == now);

    ++g_tests_passed;
}

void test_structs_unique_ptr_and_intrusive() {
    CHECK(roundtrip(EmptyTag{}) == EmptyTag{});

    BigStruct40 big{};
    big.f01 = 1;
    big.f20 = 20;
    big.f40 = 40;
    const auto big_rt = roundtrip(big);
    CHECK(big_rt.f01 == 1 && big_rt.f20 == 20 && big_rt.f40 == 40);

    // Recursive tree via std::unique_ptr
    auto root = std::make_unique<TreeNode>();
    root->value = 10;
    root->left = std::make_unique<TreeNode>();
    root->left->value = 5;
    root->right = std::make_unique<TreeNode>();
    root->right->value = 20;
    const auto tree_rt = roundtrip(root);
    CHECK(tree_rt && tree_rt->value == 10);
    CHECK(tree_rt->left && tree_rt->left->value == 5 && !tree_rt->left->left);
    CHECK(tree_rt->right && tree_rt->right->value == 20);

    std::unique_ptr<int> null_ptr;
    CHECK(roundtrip(null_ptr) == nullptr);

    // Intrusive serialize with Archive::is_reading
    IntrusiveRecord rec{"hp", 25, 0};
    const auto rec_rt = roundtrip(rec);
    CHECK(rec_rt.tag == "hp" && rec_rt.raw_value == 25 && rec_rt.derived_doubled == 50);

    // type_fingerprint helper
    CHECK(cask::type_fingerprint<Vec3>() == cask::TypeTag<Vec3>::hash());
    CHECK(cask::type_fingerprint<Vec3>() != cask::type_fingerprint<EmptyTag>());

    ++g_tests_passed;
}

void test_compression_and_hash_chain() {
    // Repetitive structured payload compresses cleanly and shrinks substantially
    std::vector<std::string> repetitive;
    for (int i = 0; i < 400; ++i) {
        repetitive.push_back("track_pattern_00" + std::to_string(i % 7) + "_melovio_audio_clip");
    }

    const auto raw_bytes = cask::serialize(repetitive, cask::SaveOptions{false});
    const auto cmp_bytes = cask::serialize(repetitive, cask::SaveOptions{true});
    CHECK(cmp_bytes.size() < raw_bytes.size() / 2u);

    const auto info = cask::inspect(cmp_bytes);
    CHECK(info.compressed);
    CHECK(info.checksum_valid);
    CHECK(info.stored_payload_size < info.uncompressed_payload_size);

    const auto restored = cask::deserialize<std::vector<std::string>>(cmp_bytes);
    CHECK(restored == repetitive);

    // try_inspect buffer & vector overloads
    const auto ti_vec = cask::try_inspect(cmp_bytes);
    CHECK(ti_vec.ok() && ti_vec.value().compressed);
    const auto ti_ptr = cask::try_inspect(cmp_bytes.data(), cmp_bytes.size());
    CHECK(ti_ptr.ok() && ti_ptr.value().checksum_valid);

    ++g_tests_passed;
}

void test_bundle() {
    cask::Bundle b;
    CHECK(b.empty());
    b.set("player_name", std::string("Art"));
    b.set("position", Vec3{1.0f, 2.0f, 3.0f});
    b.set("scores", std::vector<int>{100, 200, 300}, cask::SaveOptions{true});

    CHECK(b.size() == 3u);
    CHECK(b.has("position"));
    CHECK(!b.has("missing"));

    const auto bytes = cask::serialize(b, cask::SaveOptions{true});
    const auto b2 = cask::deserialize<cask::Bundle>(bytes);
    CHECK(b2 == b);
    CHECK(b2.get<std::string>("player_name") == "Art");
    CHECK(b2.get<Vec3>("position") == (Vec3{1.0f, 2.0f, 3.0f}));
    CHECK(b2.get_or<int>("future_v2_field", 777) == 777);

    // Wrong type on existing key returns TypeMismatch
    const auto wrong = b2.try_get<int>("player_name");
    CHECK(!wrong && wrong.code() == cask::ErrorCode::TypeMismatch);

    // Missing key returns KeyNotFound
    const auto missing = b2.try_get<int>("nonexistent");
    CHECK(!missing && missing.code() == cask::ErrorCode::KeyNotFound);
    CHECK_THROWS(b2.get<int>("nonexistent"), cask::KeyNotFoundError);

    // Inspect entry inside bundle
    const auto entry_info = b2.try_inspect("scores");
    CHECK(entry_info.ok() && entry_info.value().checksum_valid);

    auto keys = b2.keys();
    CHECK(keys.size() == 3u);

    ++g_tests_passed;
}

void test_streams_and_file_io() {
    // Multi-frame sequential stream I/O
    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    cask::save(ss, std::string("header_frame"));
    cask::save(ss, Vec3{9.0f, 8.0f, 7.0f}, cask::SaveOptions{true});
    cask::save(ss, 1337);

    CHECK(cask::load<std::string>(ss) == "header_frame");
    const auto info_pos = ss.tellg();
    const auto stream_info = cask::try_inspect(ss);
    CHECK(stream_info.ok() && stream_info.value().checksum_valid);
    ss.seekg(info_pos);
    CHECK(cask::load<Vec3>(ss) == (Vec3{9.0f, 8.0f, 7.0f}));
    CHECK(cask::try_load<int>(ss).value() == 1337);

    // File I/O with create_directories = true
    const auto base_dir = std::filesystem::temp_directory_path() / "cask_test_nested_dir";
    std::error_code ec;
    std::filesystem::remove_all(base_dir, ec);

    const auto nested_file = base_dir / "a" / "b" / "state.cask";
    cask::SaveOptions opts;
    opts.compress = true;
    opts.create_directories = true;

    const auto save_res = cask::try_save(nested_file, Vec3{3.0f, 4.0f, 5.0f}, opts);
    CHECK(save_res.ok());
    CHECK(std::filesystem::exists(nested_file));

    const auto loaded = cask::try_load<Vec3>(nested_file);
    CHECK(loaded.ok() && loaded.value() == (Vec3{3.0f, 4.0f, 5.0f}));

    std::filesystem::remove_all(base_dir, ec);
    ++g_tests_passed;
}

void test_corruption_and_security_guards() {
    // 1. CRC-32 bit flip detection
    auto bytes = cask::serialize(std::string("integrity matters"));
    bytes.back() ^= 0x01u;
    CHECK_THROWS(cask::deserialize<std::string>(bytes), cask::ChecksumError);
    const auto bad_info = cask::inspect(bytes);
    CHECK(!bad_info.checksum_valid);

    // 2. Type mismatch detection
    const auto int_bytes = cask::serialize(42);
    CHECK_THROWS(cask::deserialize<std::string>(int_bytes), cask::TypeMismatchError);

    // 3. skip_type_check option
    cask::SaveOptions no_type;
    no_type.skip_type_check = true;
    const auto untyped = cask::serialize(std::uint32_t{0x12345678u}, no_type);
    CHECK(!cask::inspect(untyped).type_checked);
    CHECK(cask::deserialize<std::int32_t>(untyped) == 0x12345678);

    // 4. Truncation & trailing garbage
    auto truncated = int_bytes;
    truncated.pop_back();
    CHECK_THROWS(cask::deserialize<int>(truncated), cask::DataError);

    auto trailing = int_bytes;
    trailing.push_back(0x00u);
    CHECK_THROWS(cask::deserialize<int>(trailing), cask::DataError);

    // 5. Legacy SimpleDat magic detection
    const std::vector<std::uint8_t> legacy_le{'T', 'A', 'D', 'S', 0, 0, 0, 0};
    CHECK_THROWS(cask::inspect(legacy_le), cask::VersionError);

    // 6. Nesting depth guard via recursive unique_ptr chain
    auto deep = std::make_unique<TreeNode>();
    TreeNode* cur = deep.get();
    for (std::size_t i = 0; i < cask::MAX_NESTING_DEPTH + 5u; ++i) {
        cur->left = std::make_unique<TreeNode>();
        cur = cur->left.get();
    }
    const auto depth_res = cask::try_serialize(deep);
    CHECK(!depth_res && depth_res.code() == cask::ErrorCode::NestingDepthExceeded);

    // 7. Corrupt bitset padding bits rejected
    std::bitset<5> bs5(0b10101u);
    auto bs_frame = cask::serialize(bs5);
    // Flip an unused high bit in payload byte and fix CRC so reader checks padding
    bs_frame[28] |= 0x80u;
    const std::uint32_t new_crc = cask::detail::crc32(bs_frame.data() + 28, 1u);
    cask::detail::encode_u32_le(bs_frame.data() + 24, new_crc);
    CHECK_THROWS(cask::deserialize<std::bitset<5>>(bs_frame), cask::DataError);

    ++g_tests_passed;
}

} // namespace

int main() {
    test_scalars_and_enums();
    test_strings_and_paths();
    test_stl_containers();
    test_structs_unique_ptr_and_intrusive();
    test_compression_and_hash_chain();
    test_bundle();
    test_streams_and_file_io();
    test_corruption_and_security_guards();

    std::cout << "All " << g_tests_passed << " Cask v" << cask::LIBRARY_VERSION
              << " test suites passed!\n";
    return 0;
}
