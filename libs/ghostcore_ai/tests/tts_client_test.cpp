#include "ghostcore_ai/tts_client.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <atomic>
#include <memory>
#include <string>

namespace {

class MockTtsTransport final : public ghostcore_ai::IHttpTransport {
public:
    long status_code = 200;
    std::string payload = "RIFF\x24\x00\x00\x00WAVEfmt ";
    ghostcore_ai::HttpRequest last_request{};

    ghostcore_ai::HttpResponse post_stream(
        const ghostcore_ai::HttpRequest& request,
        const ghostcore_ai::HttpStreamCallbacks& callbacks) override {
        last_request = request;
        ghostcore_ai::HttpResponse resp{};
        resp.status_code = status_code;
        if (status_code >= 200 && status_code < 300 && callbacks.on_chunk) {
            (void)callbacks.on_chunk(payload);
        }
        return resp;
    }

    ghostcore_ai::HttpResponse send_request(
        const ghostcore_ai::HttpRequest&,
        const std::atomic<bool>*) override {
        return {};
    }
};

}  // namespace

TEST_CASE("TtsClient sends OpenAI-compatible /v1/audio/speech payload and returns WAV bytes", "[tts_client]") {
    auto transport = std::make_shared<MockTtsTransport>();
    ghostcore_ai::TtsClient client(transport);

    ghostcore_ai::TtsConfig cfg{};
    cfg.enabled = true;
    std::atomic<bool> cancel{false};

    const auto res = client.synthesize(cfg, "GhostCore is ready.", cancel);
    REQUIRE(res.ok);
    REQUIRE(res.status_code == 200);
    REQUIRE(res.wav_bytes.size() == transport->payload.size());
    REQUIRE(transport->last_request.url == "http://localhost:8000/v1/audio/speech");

    const auto body = nlohmann::json::parse(transport->last_request.body);
    REQUIRE(body["model"] == "qwen3-tts");
    REQUIRE(body["voice"] == "default");
    REQUIRE(body["response_format"] == "wav");
    REQUIRE(body["input"] == "GhostCore is ready.");
}
