#pragma once

#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/sse_router.hpp"

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace ghostcore::win32 {

struct AiProviderActiveEvent {
    std::string provider_name;
};

struct AiTokenEvent {
    std::string token;
};

struct AiFailoverEvent {
    std::string from_name;
    std::string to_name;
    int status_code = 0;
};

struct AiCompleteEvent {
    std::string provider_name;
};

struct AiErrorEvent {
    std::string message;
};

struct AiProviderTestEvent {
    ghostcore_ai::ProviderTestResult result;
};

struct AiChainTestDoneEvent {};

using AiUiEvent = std::variant<
    AiProviderActiveEvent,
    AiTokenEvent,
    AiFailoverEvent,
    AiCompleteEvent,
    AiErrorEvent,
    AiProviderTestEvent,
    AiChainTestDoneEvent>;

class AiWorker final {
public:
    AiWorker() = default;
    ~AiWorker();

    AiWorker(const AiWorker&) = delete;
    AiWorker& operator=(const AiWorker&) = delete;

    void startStream(
        std::vector<ghostcore_ai::ProviderConfig> providers,
        ghostcore_ai::StreamRequest request);

    void testFailoverChain(std::vector<ghostcore_ai::ProviderConfig> providers);

    void cancel() noexcept;
    void shutdown() noexcept;

    [[nodiscard]] bool isStreaming() const noexcept {
        return streaming_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] bool isTestingChain() const noexcept {
        return testingChain_.load(std::memory_order_relaxed);
    }

    // Drain all queued events on the UI thread.
    [[nodiscard]] std::vector<AiUiEvent> drainEvents();

private:
    void pushEvent(AiUiEvent event);

    ghostcore_ai::SseRouter router_;
    std::jthread streamThread_;
    std::jthread testThread_;

    std::atomic<bool> streamCancel_{false};
    std::atomic<bool> testCancel_{false};
    std::atomic<bool> streaming_{false};
    std::atomic<bool> testingChain_{false};

    std::mutex queueMutex_;
    std::deque<AiUiEvent> queue_;
};

}  // namespace ghostcore::win32
