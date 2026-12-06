#include "ghostcore_ai/tts_client.hpp"

#include <nlohmann/json.hpp>

#include <utility>

namespace ghostcore_ai {

TtsClient::TtsClient(std::shared_ptr<IHttpTransport> transport)
    : transport_(
          transport ? std::move(transport) : std::make_shared<CurlHttpTransport>()) {}

std::string TtsClient::build_request_body(
    const TtsConfig& config,
    std::string_view input_text) {
    nlohmann::json body{
        {"model", config.model},
        {"voice", config.voice},
        {"input", std::string(input_text)},
        {"response_format", config.response_format},
    };
    return body.dump();
}

TtsResult TtsClient::synthesize(
    const TtsConfig& config,
    std::string_view input_text,
    std::atomic<bool>& cancel_flag) const {
    TtsResult result{};
    if (input_text.empty()) {
        result.error_message = "Empty TTS input text.";
        return result;
    }
    if (cancel_flag.load(std::memory_order_relaxed)) {
        result.cancelled = true;
        return result;
    }

    HttpRequest req{};
    req.url = config.endpoint_url;
    req.method = "POST";
    req.timeout_ms = config.timeout_ms > 0 ? config.timeout_ms : 15000;
    req.body = build_request_body(config, input_text);
    req.headers.emplace_back("Content-Type", "application/json");
    req.headers.emplace_back("Accept", "audio/wav");
    if (!config.api_key.empty()) {
        req.headers.emplace_back("Authorization", "Bearer " + config.api_key);
    }

    HttpStreamCallbacks cbs{};
    cbs.on_chunk = [&](std::string_view chunk) -> bool {
        if (cancel_flag.load(std::memory_order_relaxed)) {
            return false;
        }
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(chunk.data());
        result.wav_bytes.insert(result.wav_bytes.end(), bytes, bytes + chunk.size());
        return true;
    };
    cbs.is_cancelled = [&cancel_flag]() -> bool {
        return cancel_flag.load(std::memory_order_relaxed);
    };

    const HttpResponse resp = transport_->post_stream(req, cbs);
    result.status_code = static_cast<int>(resp.status_code);

    if (resp.cancelled || cancel_flag.load(std::memory_order_relaxed)) {
        result.cancelled = true;
        result.wav_bytes.clear();
        return result;
    }

    if (resp.timed_out || resp.transport_error ||
        resp.status_code < 200 || resp.status_code >= 300) {
        result.error_message = !resp.error_message.empty()
            ? resp.error_message
            : ("Local TTS server returned HTTP " + std::to_string(resp.status_code));
        result.wav_bytes.clear();
        return result;
    }

    result.ok = !result.wav_bytes.empty();
    if (!result.ok) {
        result.error_message = "Local TTS server returned empty audio payload.";
    }
    return result;
}

}  // namespace ghostcore_ai
