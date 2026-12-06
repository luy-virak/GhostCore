#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/sse_router.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

struct MockBehavior {
    long status_code = 200;
    bool timed_out = false;
    bool transport_error = false;
    double latency_ms = 12.5;
    std::vector<std::string> chunks;
};

class MockHttpTransport final : public ghostcore_ai::IHttpTransport {
public:
    std::vector<MockBehavior> stream_responses;
    std::vector<MockBehavior> request_responses;
    std::vector<ghostcore_ai::HttpRequest> recorded_requests;

    ghostcore_ai::HttpResponse post_stream(
        const ghostcore_ai::HttpRequest& request,
        const ghostcore_ai::HttpStreamCallbacks& callbacks) override {
        recorded_requests.push_back(request);

        ghostcore_ai::HttpResponse resp{};
        if (stream_index_ >= stream_responses.size()) {
            resp.transport_error = true;
            resp.error_message = "No mock stream response configured";
            return resp;
        }

        const auto& behavior = stream_responses[stream_index_++];
        resp.status_code = behavior.status_code;
        resp.timed_out = behavior.timed_out;
        resp.transport_error = behavior.transport_error;
        resp.latency_ms = behavior.latency_ms;

        for (const auto& chunk : behavior.chunks) {
            if (callbacks.is_cancelled && callbacks.is_cancelled()) {
                resp.cancelled = true;
                return resp;
            }
            if (callbacks.on_chunk && !callbacks.on_chunk(chunk)) {
                resp.cancelled = true;
                return resp;
            }
        }
        return resp;
    }

    ghostcore_ai::HttpResponse send_request(
        const ghostcore_ai::HttpRequest& request,
        const std::atomic<bool>* cancel_flag) override {
        recorded_requests.push_back(request);

        ghostcore_ai::HttpResponse resp{};
        if (cancel_flag != nullptr && cancel_flag->load()) {
            resp.cancelled = true;
            return resp;
        }
        if (request_index_ >= request_responses.size()) {
            resp.transport_error = true;
            resp.error_message = "No mock request response configured";
            return resp;
        }

        const auto& behavior = request_responses[request_index_++];
        resp.status_code = behavior.status_code;
        resp.timed_out = behavior.timed_out;
        resp.transport_error = behavior.transport_error;
        resp.latency_ms = behavior.latency_ms;
        return resp;
    }

private:
    std::size_t stream_index_ = 0;
    std::size_t request_index_ = 0;
};

}  // namespace

TEST_CASE("SseLineParser buffers partial TCP chunks across data lines", "[sse_router]") {
    ghostcore_ai::SseLineParser parser;
    std::string combined;
    std::vector<std::string> tokens;

    auto onToken = [&](std::string_view token) {
        combined.append(token.data(), token.size());
        tokens.emplace_back(token);
    };

    // Split arbitrarily mid-prefix, mid-JSON, across CRLF and keepalive comments.
    parser.feed(": keep-alive\r\n", onToken);
    parser.feed("da", onToken);
    parser.feed("ta: {\"choices\":[{\"delta\":{\"con", onToken);
    parser.feed("tent\":\"Hello\"}}]}\r\n\r\n", onToken);
    parser.feed("data: {\"choices\":[{\"delta\":{\"content\":\" Ghost", onToken);
    parser.feed("Core!\"}}]}\ndata: [DO", onToken);
    parser.feed("NE]\n", onToken);
    parser.flush(onToken);

    REQUIRE(parser.done());
    REQUIRE(tokens.size() == 2);
    REQUIRE(tokens[0] == "Hello");
    REQUIRE(tokens[1] == " GhostCore!");
    REQUIRE(combined == "Hello GhostCore!");
}

TEST_CASE("SseRouter filters providers by vision capability and serializes image_url", "[sse_router]") {
    const auto providers = ghostcore_ai::default_providers();
    REQUIRE(providers.size() == 4);

    const auto visionOnly = ghostcore_ai::SseRouter::filter_providers(providers, true);
    REQUIRE(visionOnly.size() == 2);
    REQUIRE(visionOnly[0].name == "Google AI Studio");
    REQUIRE(visionOnly[1].name == "OpenRouter Free");

    auto transport = std::make_shared<MockHttpTransport>();
    transport->stream_responses.push_back(MockBehavior{
        .status_code = 200,
        .chunks = {
            "data: {\"choices\":[{\"delta\":{\"content\":\"Screenshot analyzed\"}}]}\n",
            "data: [DONE]\n",
        },
    });

    ghostcore_ai::SseRouter router(transport);
    ghostcore_ai::StreamRequest req{};
    req.messages.push_back(ghostcore_ai::ChatMessage{
        .role = "user",
        .text = "What error is shown?",
        .image_base64_jpegs = {"/9j/4AAQSkZJRgABAQ=="},
    });

    // Put a non-vision provider first to verify it is skipped automatically for image messages.
    std::vector<ghostcore_ai::ProviderConfig> ordered = {
        providers[2],  // DeepSeek / Qwen (supports_vision = false)
        providers[0],  // Google AI Studio (supports_vision = true)
    };

    std::atomic<bool> cancel{false};
    const auto result = router.stream_chat(ordered, req, {}, cancel);

    REQUIRE(result.success);
    REQUIRE(result.provider_used == "Google AI Studio");
    REQUIRE(result.full_text == "Screenshot analyzed");
    REQUIRE(transport->recorded_requests.size() == 1);

    const auto body = nlohmann::json::parse(transport->recorded_requests[0].body);
    REQUIRE(body["messages"][0]["content"].is_array());
    REQUIRE(body["messages"][0]["content"][1]["type"] == "image_url");
    REQUIRE(
        body["messages"][0]["content"][1]["image_url"]["url"] ==
        "data:image/jpeg;base64,/9j/4AAQSkZJRgABAQ==");
}

TEST_CASE("SseRouter fails over cleanly on HTTP 429 from Provider 1 to Provider 2", "[sse_router]") {
    auto transport = std::make_shared<MockHttpTransport>();
    transport->stream_responses.push_back(MockBehavior{
        .status_code = 429,
        .chunks = {},
    });
    transport->stream_responses.push_back(MockBehavior{
        .status_code = 200,
        .chunks = {
            "data: {\"choices\":[{\"delta\":{\"content\":\"Recovered \"}}]}\n",
            "data: {\"choices\":[{\"delta\":{\"content\":\"via P2\"}}]}\n",
            "data: [DONE]\n",
        },
    });

    ghostcore_ai::SseRouter router(transport);
    std::vector<ghostcore_ai::ProviderConfig> providers = {
        ghostcore_ai::ProviderConfig{
            .id = "p1",
            .name = "Google AI Studio",
            .base_url = "https://generativelanguage.googleapis.com/v1beta/openai",
            .api_key = "key-1",
            .model = "gemini-3.8-flash",
            .supports_vision = true,
            .enabled = true,
        },
        ghostcore_ai::ProviderConfig{
            .id = "p2",
            .name = "OpenRouter Free",
            .base_url = "https://openrouter.ai/api/v1",
            .api_key = "key-2",
            .model = "openrouter/free",
            .supports_vision = true,
            .enabled = true,
        },
    };

    ghostcore_ai::StreamRequest req{};
    req.messages.push_back(ghostcore_ai::ChatMessage{
        .role = "user",
        .text = "Hello",
    });

    std::string failoverFrom;
    std::string failoverTo;
    int failoverStatus = 0;
    std::string streamed;

    ghostcore_ai::StreamCallbacks cbs{};
    cbs.on_token = [&](std::string_view token) { streamed.append(token); };
    cbs.on_failover = [&](const std::string& from, const std::string& to, int code) {
        failoverFrom = from;
        failoverTo = to;
        failoverStatus = code;
    };

    std::atomic<bool> cancel{false};
    const auto result = router.stream_chat(providers, req, cbs, cancel);

    REQUIRE(result.success);
    REQUIRE(result.provider_used == "OpenRouter Free");
    REQUIRE(result.full_text == "Recovered via P2");
    REQUIRE(streamed == "Recovered via P2");
    REQUIRE(failoverFrom == "Google AI Studio");
    REQUIRE(failoverTo == "OpenRouter Free");
    REQUIRE(failoverStatus == 429);
    REQUIRE(transport->recorded_requests.size() == 2);
}

TEST_CASE("SseRouter honors immediate cancellation and reports test_provider latency", "[sse_router]") {
    auto transport = std::make_shared<MockHttpTransport>();
    transport->stream_responses.push_back(MockBehavior{
        .status_code = 200,
        .chunks = {
            "data: {\"choices\":[{\"delta\":{\"content\":\"First\"}}]}\n",
            "data: {\"choices\":[{\"delta\":{\"content\":\"Second\"}}]}\n",
        },
    });
    transport->request_responses.push_back(MockBehavior{
        .status_code = 200,
        .latency_ms = 42.5,
    });

    ghostcore_ai::SseRouter router(transport);
    auto providers = ghostcore_ai::default_providers();

    std::atomic<bool> cancel{false};
    ghostcore_ai::StreamRequest req{};
    req.messages.push_back({.role = "user", .text = "Cancel mid-stream"});

    ghostcore_ai::StreamCallbacks cbs{};
    cbs.on_token = [&](std::string_view) { cancel.store(true); };

    const auto streamResult = router.stream_chat(providers, req, cbs, cancel);
    REQUIRE(streamResult.cancelled);
    REQUIRE_FALSE(streamResult.success);
    REQUIRE(streamResult.full_text == "First");

    const auto probeResult = router.test_provider(providers[0]);
    REQUIRE(probeResult.reachable);
    REQUIRE(probeResult.status_code == 200);
    REQUIRE(probeResult.latency_ms == Catch::Approx(42.5));
}
