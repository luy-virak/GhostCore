#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ghostcore_ai {

struct ProviderConfig {
    std::string id;
    std::string name;
    std::string base_url;
    std::string api_key;
    std::string model;
    bool supports_vision = false;
    bool enabled = true;
    bool is_local = false;
    int timeout_ms = 12000;
};

struct ChatMessage {
    std::string role;  // "system", "user", or "assistant"
    std::string text;
    // Base64-encoded JPEG payloads (without the "data:image/jpeg;base64," prefix,
    // or full data URLs — normalized automatically during serialization).
    std::vector<std::string> image_base64_jpegs;

    [[nodiscard]] bool has_images() const noexcept {
        return !image_base64_jpegs.empty();
    }
};

struct PresetPrompt {
    std::string id;
    std::string label;
    std::string system_prompt;
    std::string user_prefix;
};

[[nodiscard]] inline std::vector<ProviderConfig> default_providers() {
    return {
        ProviderConfig{
            .id = "google-ai-studio",
            .name = "Google AI Studio",
            .base_url = "https://generativelanguage.googleapis.com/v1beta/openai",
            .api_key = "",
            .model = "gemini-3.8-flash",
            .supports_vision = true,
            .enabled = true,
            .is_local = false,
            .timeout_ms = 12000,
        },
        ProviderConfig{
            .id = "openrouter-free",
            .name = "OpenRouter Free",
            .base_url = "https://openrouter.ai/api/v1",
            .api_key = "",
            .model = "openrouter/free",
            .supports_vision = true,
            .enabled = true,
            .is_local = false,
            .timeout_ms = 12000,
        },
        ProviderConfig{
            .id = "deepseek-qwen",
            .name = "DeepSeek / Qwen",
            .base_url = "https://api.deepseek.com/v1",
            .api_key = "",
            .model = "deepseek-chat",
            .supports_vision = false,
            .enabled = true,
            .is_local = false,
            .timeout_ms = 12000,
        },
        ProviderConfig{
            .id = "local-ollama",
            .name = "Local Ollama",
            .base_url = "http://localhost:11434/v1",
            .api_key = "ollama",
            .model = "qwen2.5:7b",
            .supports_vision = false,
            .enabled = true,
            .is_local = true,
            .timeout_ms = 12000,
        },
    };
}

[[nodiscard]] inline std::vector<PresetPrompt> default_presets() {
    return {
        PresetPrompt{
            .id = "debug",
            .label = "Debug",
            .system_prompt =
                "You are GhostCore, a concise senior systems engineer. Diagnose root causes "
                "quickly and provide minimal, accurate fixes.",
            .user_prefix = "Debug this issue: ",
        },
        PresetPrompt{
            .id = "meeting",
            .label = "Meeting",
            .system_prompt =
                "You are GhostCore, a crisp executive meeting assistant. Give direct, "
                "bullet-pointed talking points and action items.",
            .user_prefix = "Meeting assist: ",
        },
        PresetPrompt{
            .id = "translate",
            .label = "Translate",
            .system_prompt =
                "You are GhostCore, a precise technical translator. Translate naturally and "
                "preserve technical terms.",
            .user_prefix = "Translate clearly: ",
        },
    };
}

}  // namespace ghostcore_ai
