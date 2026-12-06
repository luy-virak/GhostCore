#include "core/dpapi_vault.hpp"

#include <Windows.h>
#include <ShlObj.h>
#include <wincrypt.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

namespace ghostcore::win32 {

namespace {

struct LocalFreeGuard final {
    HLOCAL ptr = nullptr;
    std::size_t wipeBytes = 0;

    ~LocalFreeGuard() noexcept {
        if (ptr != nullptr) {
            if (wipeBytes > 0) {
                SecureZeroMemory(ptr, wipeBytes);
            }
            LocalFree(ptr);
        }
    }

    LocalFreeGuard(const LocalFreeGuard&) = delete;
    LocalFreeGuard& operator=(const LocalFreeGuard&) = delete;
    LocalFreeGuard() = default;
    LocalFreeGuard(HLOCAL p, std::size_t wipe = 0) noexcept : ptr(p), wipeBytes(wipe) {}
};

struct CoTaskMemGuard final {
    void* ptr = nullptr;
    ~CoTaskMemGuard() noexcept {
        if (ptr != nullptr) {
            CoTaskMemFree(ptr);
        }
    }
    CoTaskMemGuard(const CoTaskMemGuard&) = delete;
    CoTaskMemGuard& operator=(const CoTaskMemGuard&) = delete;
    CoTaskMemGuard() = default;
    explicit CoTaskMemGuard(void* p) noexcept : ptr(p) {}
};

std::optional<std::string> base64Encode(const BYTE* data, DWORD length) {
    if (data == nullptr || length == 0) {
        return std::string{};
    }

    DWORD required = 0;
    if (CryptBinaryToStringA(
            data,
            length,
            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
            nullptr,
            &required) == FALSE ||
        required == 0) {
        return std::nullopt;
    }

    std::string out(required, '\0');
    if (CryptBinaryToStringA(
            data,
            length,
            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
            out.data(),
            &required) == FALSE) {
        return std::nullopt;
    }

    // CryptBinaryToStringA includes a null terminator in `required` when sizing.
    while (!out.empty() && out.back() == '\0') {
        out.pop_back();
    }
    return out;
}

std::optional<std::vector<BYTE>> base64Decode(std::string_view encoded) {
    if (encoded.empty()) {
        return std::vector<BYTE>{};
    }

    DWORD required = 0;
    if (CryptStringToBinaryA(
            encoded.data(),
            static_cast<DWORD>(encoded.size()),
            CRYPT_STRING_BASE64,
            nullptr,
            &required,
            nullptr,
            nullptr) == FALSE ||
        required == 0) {
        return std::nullopt;
    }

    std::vector<BYTE> out(required);
    if (CryptStringToBinaryA(
            encoded.data(),
            static_cast<DWORD>(encoded.size()),
            CRYPT_STRING_BASE64,
            out.data(),
            &required,
            nullptr,
            nullptr) == FALSE) {
        return std::nullopt;
    }

    out.resize(required);
    return out;
}

}  // namespace

DpapiVault::DpapiVault(std::filesystem::path configPath)
    : configPath_(std::move(configPath)) {}

std::filesystem::path DpapiVault::defaultConfigPath() {
    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) &&
        appDataPath != nullptr) {
        const CoTaskMemGuard guard(appDataPath);
        return std::filesystem::path(appDataPath) / L"GhostCore" / L"config.json";
    }
    return std::filesystem::current_path() / L"GhostCore" / L"config.json";
}

std::optional<std::string> DpapiVault::encryptSecret(std::string_view plaintext) {
    if (plaintext.empty()) {
        return std::string{};
    }

    // Copy into a temporary mutable buffer so we can SecureZeroMemory it immediately after.
    std::vector<BYTE> tempPlain(plaintext.size());
    std::memcpy(tempPlain.data(), plaintext.data(), plaintext.size());

    DATA_BLOB inputBlob{};
    inputBlob.pbData = tempPlain.data();
    inputBlob.cbData = static_cast<DWORD>(tempPlain.size());

    DATA_BLOB outputBlob{};
    const BOOL ok = CryptProtectData(
        &inputBlob,
        L"GhostCoreApiKey",
        nullptr,
        nullptr,
        nullptr,
        CRYPTPROTECT_UI_FORBIDDEN,
        &outputBlob);

    SecureZeroMemory(tempPlain.data(), tempPlain.size());

    if (ok == FALSE) {
        return std::nullopt;
    }

    const LocalFreeGuard outGuard(outputBlob.pbData, 0);
    return base64Encode(outputBlob.pbData, outputBlob.cbData);
}

std::optional<std::string> DpapiVault::decryptSecret(std::string_view base64Ciphertext) {
    if (base64Ciphertext.empty()) {
        return std::string{};
    }

    auto cipherBytes = base64Decode(base64Ciphertext);
    if (!cipherBytes.has_value() || cipherBytes->empty()) {
        return std::nullopt;
    }

    DATA_BLOB inputBlob{};
    inputBlob.pbData = cipherBytes->data();
    inputBlob.cbData = static_cast<DWORD>(cipherBytes->size());

    DATA_BLOB outputBlob{};
    const BOOL ok = CryptUnprotectData(
        &inputBlob,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        CRYPTPROTECT_UI_FORBIDDEN,
        &outputBlob);

    if (ok == FALSE) {
        return std::nullopt;
    }

    // Wipe the DPAPI plaintext buffer before releasing it with LocalFree.
    const LocalFreeGuard outGuard(outputBlob.pbData, outputBlob.cbData);
    return std::string(reinterpret_cast<const char*>(outputBlob.pbData), outputBlob.cbData);
}

AppConfig DpapiVault::load() const {
    AppConfig config{};

    std::error_code ec;
    if (!std::filesystem::exists(configPath_, ec)) {
        return config;
    }

    std::ifstream file(configPath_, std::ios::binary);
    if (!file) {
        return config;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    const auto j = nlohmann::json::parse(buffer.str(), nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        return config;
    }

    if (j.contains("opacity") && j["opacity"].is_number()) {
        config.opacity = clampOpacity(j["opacity"].get<float>());
    }
    if (j.contains("capture_cadence_ms") && j["capture_cadence_ms"].is_number_integer()) {
        config.capture_cadence_ms = j["capture_cadence_ms"].get<int>();
    }
    if (j.contains("typing_cadence_ms") && j["typing_cadence_ms"].is_number_integer()) {
        config.typing_cadence_ms = j["typing_cadence_ms"].get<int>();
    }
    if (j.contains("watch_clipboard") && j["watch_clipboard"].is_boolean()) {
        config.watch_clipboard = j["watch_clipboard"].get<bool>();
    }
    if (j.contains("follow_desktop_watchdog") && j["follow_desktop_watchdog"].is_boolean()) {
        config.follow_desktop_watchdog = j["follow_desktop_watchdog"].get<bool>();
    }
    if (j.contains("audio_include_mic") && j["audio_include_mic"].is_boolean()) {
        config.audio_include_mic = j["audio_include_mic"].get<bool>();
    }
    if (j.contains("tts") && j["tts"].is_object()) {
        const auto& t = j["tts"];
        config.tts.enabled = t.value("enabled", false);
        config.tts.endpoint_url = t.value("endpoint_url", config.tts.endpoint_url);
        config.tts.model = t.value("model", config.tts.model);
        config.tts.voice = t.value("voice", config.tts.voice);
    }

    if (j.contains("hotkeys") && j["hotkeys"].is_object()) {
        const auto& hk = j["hotkeys"];
        if (hk.contains("toggle_shield") && hk["toggle_shield"].is_string()) {
            config.hotkeys.toggle_shield = hk["toggle_shield"].get<std::string>();
        }
        if (hk.contains("toggle_ghost") && hk["toggle_ghost"].is_string()) {
            config.hotkeys.toggle_ghost = hk["toggle_ghost"].get<std::string>();
        }
        if (hk.contains("toggle_hud") && hk["toggle_hud"].is_string()) {
            config.hotkeys.toggle_hud = hk["toggle_hud"].get<std::string>();
        }
        if (hk.contains("quick_type") && hk["quick_type"].is_string()) {
            config.hotkeys.quick_type = hk["quick_type"].get<std::string>();
        }
        if (hk.contains("quit") && hk["quit"].is_string()) {
            config.hotkeys.quit = hk["quit"].get<std::string>();
        }
    }

    if (j.contains("providers") && j["providers"].is_array()) {
        std::vector<ghostcore_ai::ProviderConfig> loadedProviders;
        for (const auto& item : j["providers"]) {
            if (!item.is_object()) {
                continue;
            }
            ghostcore_ai::ProviderConfig p{};
            p.id = item.value("id", std::string{});
            p.name = item.value("name", std::string{});
            p.base_url = item.value("base_url", std::string{});
            p.model = item.value("model", std::string{});
            p.supports_vision = item.value("supports_vision", false);
            p.enabled = item.value("enabled", true);
            p.is_local = item.value("is_local", false);
            p.timeout_ms = item.value("timeout_ms", 12000);

            const std::string encryptedKey = item.value("api_key_dpapi", std::string{});
            if (!encryptedKey.empty()) {
                if (auto decrypted = decryptSecret(encryptedKey); decrypted.has_value()) {
                    p.api_key = std::move(*decrypted);
                }
            }
            loadedProviders.push_back(std::move(p));
        }
        if (!loadedProviders.empty()) {
            config.providers = std::move(loadedProviders);
        }
    }

    if (j.contains("presets") && j["presets"].is_array()) {
        std::vector<ghostcore_ai::PresetPrompt> loadedPresets;
        for (const auto& item : j["presets"]) {
            if (!item.is_object()) {
                continue;
            }
            ghostcore_ai::PresetPrompt preset{};
            preset.id = item.value("id", std::string{});
            preset.label = item.value("label", std::string{});
            preset.system_prompt = item.value("system_prompt", std::string{});
            preset.user_prefix = item.value("user_prefix", std::string{});
            loadedPresets.push_back(std::move(preset));
        }
        if (!loadedPresets.empty()) {
            config.presets = std::move(loadedPresets);
        }
    }

    return config;
}

bool DpapiVault::save(const AppConfig& config) const {
    std::error_code ec;
    const auto parentDir = configPath_.parent_path();
    if (!parentDir.empty()) {
        std::filesystem::create_directories(parentDir, ec);
        if (ec) {
            return false;
        }
    }

    nlohmann::json providersJson = nlohmann::json::array();
    for (const auto& p : config.providers) {
        std::string encryptedKey;
        if (!p.api_key.empty()) {
            auto encrypted = encryptSecret(p.api_key);
            if (!encrypted.has_value()) {
                return false;
            }
            encryptedKey = std::move(*encrypted);
        }

        providersJson.push_back({
            {"id", p.id},
            {"name", p.name},
            {"base_url", p.base_url},
            {"api_key_dpapi", encryptedKey},
            {"model", p.model},
            {"supports_vision", p.supports_vision},
            {"enabled", p.enabled},
            {"is_local", p.is_local},
            {"timeout_ms", p.timeout_ms},
        });
    }

    nlohmann::json presetsJson = nlohmann::json::array();
    for (const auto& preset : config.presets) {
        presetsJson.push_back({
            {"id", preset.id},
            {"label", preset.label},
            {"system_prompt", preset.system_prompt},
            {"user_prefix", preset.user_prefix},
        });
    }

    nlohmann::json root{
        {"version", 1},
        {"opacity", clampOpacity(config.opacity)},
        {"capture_cadence_ms", config.capture_cadence_ms},
        {"typing_cadence_ms", config.typing_cadence_ms},
        {"watch_clipboard", config.watch_clipboard},
        {"follow_desktop_watchdog", config.follow_desktop_watchdog},
        {"audio_include_mic", config.audio_include_mic},
        {"tts",
         {
             {"enabled", config.tts.enabled},
             {"endpoint_url", config.tts.endpoint_url},
             {"model", config.tts.model},
             {"voice", config.tts.voice},
         }},
        {"hotkeys",
         {
             {"toggle_shield", config.hotkeys.toggle_shield},
             {"toggle_ghost", config.hotkeys.toggle_ghost},
             {"toggle_hud", config.hotkeys.toggle_hud},
             {"quick_type", config.hotkeys.quick_type},
             {"quit", config.hotkeys.quit},
         }},
        {"providers", std::move(providersJson)},
        {"presets", std::move(presetsJson)},
    };

    std::ofstream file(configPath_, std::ios::binary | std::ios::trunc);
    if (!file) {
        return false;
    }
    file << root.dump(2);
    return file.good();
}

}  // namespace ghostcore::win32
