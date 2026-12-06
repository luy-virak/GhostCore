#pragma once

#include "ghostcore/hud_state.hpp"
#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/tts_client.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ghostcore::win32 {

struct HotkeyConfig {
    std::string toggle_shield = "Ctrl+Shift+H";
    std::string toggle_ghost = "Ctrl+Shift+I";
    std::string toggle_hud = "Ctrl+Shift+M";
    std::string quick_type = "Ctrl+Shift+Space";
    std::string quit = "Ctrl+Shift+Q";
};

struct AppConfig {
    std::vector<ghostcore_ai::ProviderConfig> providers = ghostcore_ai::default_providers();
    std::vector<ghostcore_ai::PresetPrompt> presets = ghostcore_ai::default_presets();
    float opacity = kDefaultHudOpacity;
    HotkeyConfig hotkeys{};
    int capture_cadence_ms = 1500;
    // 0 = Instant (0ms/char); >0 = Natural randomized cadence (default 40ms -> 25..55ms/char)
    int typing_cadence_ms = 40;
    bool watch_clipboard = false;
    bool follow_desktop_watchdog = false;
    bool audio_include_mic = false;
    ghostcore_ai::TtsConfig tts{};
};

class DpapiVault final {
public:
    DpapiVault() = default;
    explicit DpapiVault(std::filesystem::path configPath);

    [[nodiscard]] static std::filesystem::path defaultConfigPath();

    [[nodiscard]] static std::optional<std::string> encryptSecret(std::string_view plaintext);
    [[nodiscard]] static std::optional<std::string> decryptSecret(std::string_view base64Ciphertext);

    [[nodiscard]] AppConfig load() const;
    [[nodiscard]] bool save(const AppConfig& config) const;

    [[nodiscard]] const std::filesystem::path& configPath() const noexcept { return configPath_; }

private:
    std::filesystem::path configPath_ = defaultConfigPath();
};

}  // namespace ghostcore::win32
