#include "ghostcore_ai/sse_router.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <mutex>
#include <utility>

namespace ghostcore_ai {

namespace {

std::once_flag g_curlGlobalInitOnce;
std::atomic<bool> g_curlInitialized{false};

struct CurlHandleDeleter {
    void operator()(CURL* handle) const noexcept {
        if (handle != nullptr) {
            curl_easy_cleanup(handle);
        }
    }
};

struct CurlSlistDeleter {
    void operator()(curl_slist* list) const noexcept {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
    }
};

using ScopedCurl = std::unique_ptr<CURL, CurlHandleDeleter>;
using ScopedSlist = std::unique_ptr<curl_slist, CurlSlistDeleter>;

struct CurlTransferContext {
    const HttpStreamCallbacks* callbacks = nullptr;
    const std::atomic<bool>* cancel_flag = nullptr;
    bool aborted_by_callback = false;
};

std::size_t curl_write_callback(
    char* ptr,
    std::size_t size,
    std::size_t nmemb,
    void* userdata) {
    const std::size_t total = size * nmemb;
    auto* ctx = static_cast<CurlTransferContext*>(userdata);
    if (ctx == nullptr) {
        return total;
    }

    if (ctx->cancel_flag != nullptr && ctx->cancel_flag->load(std::memory_order_relaxed)) {
        ctx->aborted_by_callback = true;
        return 0;
    }

    if (ctx->callbacks != nullptr) {
        if (ctx->callbacks->is_cancelled && ctx->callbacks->is_cancelled()) {
            ctx->aborted_by_callback = true;
            return 0;
        }
        if (ctx->callbacks->on_chunk) {
            if (!ctx->callbacks->on_chunk(std::string_view(ptr, total))) {
                ctx->aborted_by_callback = true;
                return 0;
            }
        }
    }
    return total;
}

int curl_xferinfo_callback(
    void* clientp,
    curl_off_t /*dltotal*/,
    curl_off_t /*dlnow*/,
    curl_off_t /*ultotal*/,
    curl_off_t /*ulnow*/) {
    auto* ctx = static_cast<CurlTransferContext*>(clientp);
    if (ctx == nullptr) {
        return 0;
    }
    if (ctx->cancel_flag != nullptr && ctx->cancel_flag->load(std::memory_order_relaxed)) {
        ctx->aborted_by_callback = true;
        return 1;
    }
    if (ctx->callbacks != nullptr && ctx->callbacks->is_cancelled &&
        ctx->callbacks->is_cancelled()) {
        ctx->aborted_by_callback = true;
        return 1;
    }
    return 0;
}

std::string strip_trailing_slash(std::string_view url) {
    while (!url.empty() && url.back() == '/') {
        url.remove_suffix(1);
    }
    return std::string(url);
}

bool should_failover_response(const HttpResponse& resp) noexcept {
    if (resp.cancelled) {
        return false;
    }
    if (resp.timed_out || resp.transport_error) {
        return true;
    }
    if (resp.status_code == 429 || resp.status_code == 402) {
        return true;
    }
    if (resp.status_code >= 500 && resp.status_code <= 599) {
        return true;
    }
    return false;
}

bool request_requires_vision(const StreamRequest& request) noexcept {
    if (request.needs_vision) {
        return true;
    }
    for (const auto& msg : request.messages) {
        if (msg.has_images()) {
            return true;
        }
    }
    return false;
}

HttpResponse execute_curl_request(
    const HttpRequest& request,
    const HttpStreamCallbacks* stream_callbacks,
    const std::atomic<bool>* cancel_flag) {
    HttpResponse response{};
    const auto start = std::chrono::steady_clock::now();

    ScopedCurl curl(curl_easy_init());
    if (!curl) {
        response.transport_error = true;
        response.error_message = "Failed to initialize libcurl easy handle";
        return response;
    }

    ScopedSlist headers;
    for (const auto& [k, v] : request.headers) {
        const std::string line = k + ": " + v;
        headers.reset(curl_slist_append(headers.release(), line.c_str()));
    }

    CurlTransferContext ctx{};
    ctx.callbacks = stream_callbacks;
    ctx.cancel_flag = cancel_flag;

    curl_easy_setopt(curl.get(), CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(
        curl.get(),
        CURLOPT_TIMEOUT_MS,
        static_cast<long>(request.timeout_ms > 0 ? request.timeout_ms : 12000));
    curl_easy_setopt(
        curl.get(),
        CURLOPT_CONNECTTIMEOUT_MS,
        static_cast<long>(request.timeout_ms > 0 ? request.timeout_ms : 12000));

    if (request.method == "POST") {
        curl_easy_setopt(curl.get(), CURLOPT_POST, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, request.body.c_str());
        curl_easy_setopt(
            curl.get(),
            CURLOPT_POSTFIELDSIZE_LARGE,
            static_cast<curl_off_t>(request.body.size()));
    } else if (request.method == "GET") {
        curl_easy_setopt(curl.get(), CURLOPT_HTTPGET, 1L);
    } else {
        curl_easy_setopt(curl.get(), CURLOPT_CUSTOMREQUEST, request.method.c_str());
    }

    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, &curl_write_callback);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &ctx);

    curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, &curl_xferinfo_callback);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &ctx);

    const CURLcode code = curl_easy_perform(curl.get());
    const auto end = std::chrono::steady_clock::now();
    response.latency_ms =
        std::chrono::duration<double, std::milli>(end - start).count();

    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &response.status_code);

    if (ctx.aborted_by_callback || code == CURLE_ABORTED_BY_CALLBACK) {
        response.cancelled = true;
        response.error_message = "Request cancelled";
    } else if (code == CURLE_OPERATION_TIMEDOUT) {
        response.timed_out = true;
        response.error_message = "Request timed out";
    } else if (code != CURLE_OK) {
        response.transport_error = true;
        response.error_message = curl_easy_strerror(code);
    }

    return response;
}

}  // namespace

CurlHttpTransport::CurlHttpTransport() {
    std::call_once(g_curlGlobalInitOnce, []() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        g_curlInitialized.store(true, std::memory_order_release);
    });
}

void shutdown_http_runtime() noexcept {
    if (g_curlInitialized.exchange(false, std::memory_order_acq_rel)) {
        curl_global_cleanup();
    }
}

HttpResponse CurlHttpTransport::post_stream(
    const HttpRequest& request,
    const HttpStreamCallbacks& callbacks) {
    return execute_curl_request(request, &callbacks, nullptr);
}

HttpResponse CurlHttpTransport::send_request(
    const HttpRequest& request,
    const std::atomic<bool>* cancel_flag) {
    return execute_curl_request(request, nullptr, cancel_flag);
}

void SseLineParser::feed(std::string_view chunk, const TokenCallback& on_token) {
    if (done_ || chunk.empty()) {
        return;
    }

    pending_.append(chunk.data(), chunk.size());

    std::size_t lineStart = 0;
    while (!done_) {
        const std::size_t nlPos = pending_.find('\n', lineStart);
        if (nlPos == std::string::npos) {
            break;
        }

        std::string_view line(pending_.data() + lineStart, nlPos - lineStart);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        process_line(line, on_token);
        lineStart = nlPos + 1;
    }

    if (lineStart > 0) {
        pending_.erase(0, lineStart);
    }
}

void SseLineParser::flush(const TokenCallback& on_token) {
    if (done_ || pending_.empty()) {
        pending_.clear();
        return;
    }

    std::string_view line(pending_);
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    process_line(line, on_token);
    pending_.clear();
}

void SseLineParser::reset() noexcept {
    pending_.clear();
    done_ = false;
}

void SseLineParser::process_line(std::string_view line, const TokenCallback& on_token) {
    if (line.empty() || line.front() == ':') {
        return;
    }

    constexpr std::string_view kDataPrefix = "data:";
    if (line.size() < kDataPrefix.size() ||
        line.substr(0, kDataPrefix.size()) != kDataPrefix) {
        return;
    }

    std::string_view payload = line.substr(kDataPrefix.size());
    while (!payload.empty() && (payload.front() == ' ' || payload.front() == '\t')) {
        payload.remove_prefix(1);
    }

    if (payload.empty()) {
        return;
    }

    if (payload == "[DONE]") {
        done_ = true;
        return;
    }

    const auto parsed = nlohmann::json::parse(payload, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return;
    }

    if (!parsed.contains("choices") || !parsed["choices"].is_array() ||
        parsed["choices"].empty()) {
        return;
    }

    const auto& choice = parsed["choices"][0];
    if (!choice.is_object()) {
        return;
    }

    if (choice.contains("delta") && choice["delta"].is_object()) {
        const auto& delta = choice["delta"];
        if (delta.contains("content") && delta["content"].is_string()) {
            const auto content = delta["content"].get<std::string>();
            if (!content.empty() && on_token) {
                on_token(content);
            }
        }
    } else if (choice.contains("message") && choice["message"].is_object()) {
        // Graceful fallback if a local/proxy provider sends a non-streamed message payload.
        const auto& message = choice["message"];
        if (message.contains("content") && message["content"].is_string()) {
            const auto content = message["content"].get<std::string>();
            if (!content.empty() && on_token) {
                on_token(content);
            }
        }
    }
}

SseRouter::SseRouter(std::shared_ptr<IHttpTransport> transport)
    : transport_(
          transport ? std::move(transport) : std::make_shared<CurlHttpTransport>()) {}

std::string SseRouter::build_chat_completions_url(std::string_view base_url) {
    return strip_trailing_slash(base_url) + "/chat/completions";
}

std::string SseRouter::build_models_url(std::string_view base_url) {
    return strip_trailing_slash(base_url) + "/models";
}

std::string SseRouter::build_request_body(
    const ProviderConfig& provider,
    const StreamRequest& request) {
    nlohmann::json messagesJson = nlohmann::json::array();

    for (const auto& msg : request.messages) {
        nlohmann::json item;
        item["role"] = msg.role;

        if (!msg.has_images()) {
            item["content"] = msg.text;
        } else {
            nlohmann::json contentParts = nlohmann::json::array();
            if (!msg.text.empty()) {
                contentParts.push_back({
                    {"type", "text"},
                    {"text", msg.text},
                });
            }
            for (const auto& img : msg.image_base64_jpegs) {
                const bool hasDataPrefix = img.rfind("data:", 0) == 0;
                const std::string dataUrl =
                    hasDataPrefix ? img : ("data:image/jpeg;base64," + img);
                contentParts.push_back({
                    {"type", "image_url"},
                    {"image_url", {{"url", dataUrl}}},
                });
            }
            item["content"] = std::move(contentParts);
        }

        messagesJson.push_back(std::move(item));
    }

    nlohmann::json body{
        {"model", provider.model},
        {"messages", std::move(messagesJson)},
        {"stream", true},
        {"temperature", request.temperature},
        {"max_tokens", request.max_tokens},
    };

    return body.dump();
}

std::vector<ProviderConfig> SseRouter::filter_providers(
    const std::vector<ProviderConfig>& providers,
    bool needs_vision) {
    std::vector<ProviderConfig> filtered;
    filtered.reserve(providers.size());
    for (const auto& provider : providers) {
        if (!provider.enabled) {
            continue;
        }
        if (needs_vision && !provider.supports_vision) {
            continue;
        }
        filtered.push_back(provider);
    }
    return filtered;
}

StreamResult SseRouter::stream_chat(
    const std::vector<ProviderConfig>& providers,
    const StreamRequest& request,
    const StreamCallbacks& callbacks,
    std::atomic<bool>& cancel_flag) const {
    StreamResult result{};

    const bool needsVision = request_requires_vision(request);
    const auto candidates = filter_providers(providers, needsVision);
    if (candidates.empty()) {
        result.error_message = needsVision
            ? "No enabled vision-capable AI providers configured."
            : "No enabled AI providers configured.";
        if (callbacks.on_error) {
            callbacks.on_error(result.error_message);
        }
        return result;
    }

    for (std::size_t idx = 0; idx < candidates.size(); ++idx) {
        if (cancel_flag.load(std::memory_order_relaxed)) {
            result.cancelled = true;
            return result;
        }

        const ProviderConfig& provider = candidates[idx];
        if (callbacks.on_provider_active) {
            callbacks.on_provider_active(provider.name);
        }

        HttpRequest httpReq{};
        httpReq.url = build_chat_completions_url(provider.base_url);
        httpReq.method = "POST";
        httpReq.timeout_ms = provider.timeout_ms;
        httpReq.body = build_request_body(provider, request);
        httpReq.headers.emplace_back("Content-Type", "application/json");
        httpReq.headers.emplace_back("Accept", "text/event-stream");
        if (!provider.api_key.empty()) {
            httpReq.headers.emplace_back("Authorization", "Bearer " + provider.api_key);
        }

        SseLineParser parser;
        std::string attemptText;

        auto onToken = [&](std::string_view token) {
            attemptText.append(token.data(), token.size());
            if (callbacks.on_token) {
                callbacks.on_token(token);
            }
        };

        HttpStreamCallbacks streamCbs{};
        streamCbs.on_chunk = [&](std::string_view chunk) -> bool {
            if (cancel_flag.load(std::memory_order_relaxed)) {
                return false;
            }
            parser.feed(chunk, onToken);
            return true;
        };
        streamCbs.is_cancelled = [&cancel_flag]() -> bool {
            return cancel_flag.load(std::memory_order_relaxed);
        };

        const HttpResponse httpResp = transport_->post_stream(httpReq, streamCbs);

        if (httpResp.cancelled || cancel_flag.load(std::memory_order_relaxed)) {
            result.cancelled = true;
            result.provider_used = provider.name;
            result.full_text = std::move(attemptText);
            return result;
        }

        const bool httpSuccess =
            !httpResp.timed_out &&
            !httpResp.transport_error &&
            httpResp.status_code >= 200 &&
            httpResp.status_code < 300;

        if (httpSuccess) {
            parser.flush(onToken);
            result.success = true;
            result.provider_used = provider.name;
            result.final_status_code = static_cast<int>(httpResp.status_code);
            result.full_text = std::move(attemptText);
            if (callbacks.on_complete) {
                callbacks.on_complete(provider.name);
            }
            return result;
        }

        result.final_status_code = static_cast<int>(httpResp.status_code);
        result.error_message = !httpResp.error_message.empty()
            ? httpResp.error_message
            : ("Provider '" + provider.name + "' failed with HTTP " +
               std::to_string(httpResp.status_code));

        const bool hasNext = (idx + 1) < candidates.size();
        if (hasNext && should_failover_response(httpResp)) {
            if (callbacks.on_failover) {
                callbacks.on_failover(
                    provider.name,
                    candidates[idx + 1].name,
                    static_cast<int>(httpResp.status_code));
            }
            continue;
        }

        // Non-failover error (e.g. 400/401/403) or exhausted all candidates.
        if (callbacks.on_error) {
            callbacks.on_error(result.error_message);
        }
        return result;
    }

    if (callbacks.on_error) {
        callbacks.on_error(result.error_message);
    }
    return result;
}

ProviderTestResult SseRouter::test_provider(
    const ProviderConfig& config,
    const std::atomic<bool>* cancel_flag) const {
    ProviderTestResult out{};
    out.provider_id = config.id;
    out.provider_name = config.name;

    HttpRequest req{};
    req.url = build_models_url(config.base_url);
    req.method = "GET";
    req.timeout_ms = config.timeout_ms;
    req.headers.emplace_back("Accept", "application/json");
    if (!config.api_key.empty()) {
        req.headers.emplace_back("Authorization", "Bearer " + config.api_key);
    }

    const HttpResponse resp = transport_->send_request(req, cancel_flag);
    out.status_code = static_cast<int>(resp.status_code);
    out.latency_ms = resp.latency_ms;

    if (resp.cancelled) {
        out.reachable = false;
        out.detail = "Cancelled";
    } else if (resp.timed_out) {
        out.reachable = false;
        out.detail = "Timed out";
    } else if (resp.transport_error) {
        out.reachable = false;
        out.detail = resp.error_message.empty() ? "Connection failed" : resp.error_message;
    } else if (resp.status_code >= 200 && resp.status_code < 300) {
        out.reachable = true;
        out.detail = "OK";
    } else if (resp.status_code == 401 || resp.status_code == 403) {
        out.reachable = false;
        out.detail = "Auth rejected (HTTP " + std::to_string(resp.status_code) + ")";
    } else {
        out.reachable = false;
        out.detail = "HTTP " + std::to_string(resp.status_code);
    }

    return out;
}

}  // namespace ghostcore_ai
