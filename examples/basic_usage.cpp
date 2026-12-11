#include "cask.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

struct Player {
    std::string name;
    int level = 1;
    std::vector<float> scores;
};
CASK_STRUCT(Player, name, level, scores)

struct Settings {
    float master_volume = 0.8f;
    bool fullscreen = true;

    template <typename Archive>
    void serialize(Archive& ar) {
        ar(master_volume, fullscreen);
    }
};

int main() {
    const std::filesystem::path save_path =
        std::filesystem::temp_directory_path() / "cask_example_save.cask";

    // 1. Basic atomic file save with compression
    Player p{"Aiko", 42, {98.5f, 99.2f, 100.0f}};
    cask::save(save_path, p, cask::SaveOptions{true});

    // 2. Header inspection without knowing T
    const cask::FileInfo info = cask::inspect(save_path);
    std::cout << "[File] Compressed: " << (info.compressed ? "yes" : "no")
              << ", CRC valid: " << (info.checksum_valid ? "yes" : "no")
              << ", Payload: " << info.stored_payload_size << "/"
              << info.uncompressed_payload_size << " bytes\n";

    // 3. Non-throwing Result<T> load
    auto loaded = cask::try_load<Player>(save_path);
    if (!loaded) {
        std::cerr << "Load failed: " << loaded.error() << "\n";
        return 1;
    }
    std::cout << "[Loaded] " << loaded.value().name
              << " (Lv. " << loaded.value().level << ")\n";

    // 4. Schema-evolving keyed Bundle
    cask::Bundle bundle;
    bundle.set("player", p);
    bundle.set("settings", Settings{0.65f, false});
    const auto bundle_bytes = cask::serialize(bundle, cask::SaveOptions{true});

    const auto restored = cask::deserialize<cask::Bundle>(bundle_bytes);
    const auto restored_settings = restored.get<Settings>("settings");
    const int schema_v2_bonus = restored.get_or<int>("bonus_coins", 100);
    std::cout << "[Bundle] Volume: " << restored_settings.master_volume
              << ", Bonus (defaulted): " << schema_v2_bonus << "\n";

    // 5. Multi-frame stream I/O
    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    cask::save(ss, std::string("Frame 1"));
    cask::save(ss, 2026);
    std::cout << "[Stream] " << cask::load<std::string>(ss)
              << " / " << cask::load<int>(ss) << "\n";

    std::error_code ec;
    std::filesystem::remove(save_path, ec);
    return 0;
}
