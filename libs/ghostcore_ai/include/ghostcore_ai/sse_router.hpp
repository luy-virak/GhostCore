#pragma once

#include "ghostcore_ai/provider.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ghostcore_ai {

// Releases global libcurl state cleanly during application shutdown.
void shutdown_http_runtime() noexcept;

struct HttpRequest {
    std::string url;
    std::string method = "POST";
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    int timeout_ms = 12000;
};

struct HttpStreamCallbacks {
    // Returns false to abort the transfer early.
    std::function<bool(std::string_view chunk)> on_chunk;
    // Returns true when the caller requests immediate cancellation.
    std::function<bool()> is_cancelled;
};

struct HttpResponse {
    long status_code = 0;
    bool timed_out = false;
    bool cancelled = false;
    bool transport_error = false;
    std::string error_message;
    double latency_ms = 0.0;
};

class IHttpTransport {
public:
    virtual ~IHttpTransport() = default;

    [[nodiscard]] virtual HttpResponse post_stream(
        const HttpRequest& request,
        const HttpStreamCallbacks& callbacks) = 0;

    [[nodiscard]] virtual HttpResponse send_request(
        const HttpRequest& request,
        const std::atomic<bool>* cancel_flag) = 0;
};

class CurlHttpTransport final : public IHttpTransport {
public:
    CurlHttpTransport();
    ~CurlHttpTransport() override = default;

    [[nodiscard]] HttpResponse post_stream(
        const HttpRequest& request,
        const HttpStreamCallbacks& callbacks) override;

    [[nodiscard]] HttpResponse send_request(
        const HttpRequest& request,
        const std::atomic<bool>* cancel_flag) override;
};

// Buffers arbitrary partial TCP chunks and emits parsed OpenAI SSE content tokens.
class SseLineParser final {
public:
    using TokenCallback = std::function<void(std::string_view token)>;

    void feed(std::string_view chunk, const TokenCallback& on_token);
    void flush(const TokenCallback& on_token);
    [[nodiscard]] bool done() const noexcept { return done_; }
    void reset() noexcept;

private:
    void process_line(std::string_view line, const TokenCallback& on_token);

    std::string pending_;
    bool done_ = false;
};

struct StreamRequest {
    std::vector<ChatMessage> messages;
    bool needs_vision = false;
    float temperature = 0.3f;
    int max_tokens = 1024;
};

struct StreamCallbacks {
    std::function<void(std::string_view token)> on_token;
    std::function<void(const std::string& from_name, const std::string& to_name, int status_code)>
        on_failover;
    std::function<void(const std::string& provider_name)> on_provider_active;
    std::function<void(const std::string& provider_name)> on_complete;
    std::function<void(const std::string& error_message)> on_error;
};

struct StreamResult {
    bool success = false;
    bool cancelled = false;
    std::string provider_used;
    int final_status_code = 0;
    std::string error_message;
    std::string full_text;
};

struct ProviderTestResult {
    std::string provider_id;
    std::string provider_name;
    bool reachable = false;
    int status_code = 0;
    double latency_ms = 0.0;
    std::string detail;
};

class SseRouter final {
public:
    explicit SseRouter(std::shared_ptr<IHttpTransport> transport = nullptr);

    [[nodiscard]] static std::string build_chat_completions_url(std::string_view base_url);
    [[nodiscard]] static std::string build_models_url(std::string_view base_url);
    [[nodiscard]] static std::string build_request_body(
        const ProviderConfig& provider,
        const StreamRequest& request);
    [[nodiscard]] static std::vector<ProviderConfig> filter_providers(
        const std::vector<ProviderConfig>& providers,
        bool needs_vision);

    [[nodiscard]] StreamResult stream_chat(
        const std::vector<ProviderConfig>& providers,
        const StreamRequest& request,
        const StreamCallbacks& callbacks,
        std::atomic<bool>& cancel_flag) const;

    [[nodiscard]] ProviderTestResult test_provider(
        const ProviderConfig& config,
        const std::atomic<bool>* cancel_flag = nullptr) const;

private:
    std::shared_ptr<IHttpTransport> transport_;
};

}  // namespace ghostcore_ai
