#pragma once

#include "ghostcore_ai/sse_router.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ghostcore_ai {

struct TtsConfig {
    bool enabled = false;
    // Defaults to a $0 unlimited local OpenAI-compatible TTS server
    // (e.g., Qwen3-TTS, Fun-CosyVoice 3, or Chatterbox wrapper).
    std::string endpoint_url = "http://localhost:8000/v1/audio/speech";
    std::string api_key;
    std::string model = "qwen3-tts";
    std::string voice = "default";
    std::string response_format = "wav";
    int timeout_ms = 15000;
};

struct TtsResult {
    bool ok = false;
    bool cancelled = false;
    int status_code = 0;
    std::vector<std::uint8_t> wav_bytes;
    std::string error_message;
};

class TtsClient final {
public:
    explicit TtsClient(std::shared_ptr<IHttpTransport> transport = nullptr);

    [[nodiscard]] static std::string build_request_body(
        const TtsConfig& config,
        std::string_view input_text);

    [[nodiscard]] TtsResult synthesize(
        const TtsConfig& config,
        std::string_view input_text,
        std::atomic<bool>& cancel_flag) const;

private:
    std::shared_ptr<IHttpTransport> transport_;
};

}  // namespace ghostcore_ai
