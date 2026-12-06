#include "core/ai_worker.hpp"

#include <utility>

namespace ghostcore::win32 {

AiWorker::~AiWorker() {
    shutdown();
}

void AiWorker::startStream(
    std::vector<ghostcore_ai::ProviderConfig> providers,
    ghostcore_ai::StreamRequest request) {
    // Cancel and join any in-flight stream cleanly before launching the next one.
    streamCancel_.store(true, std::memory_order_relaxed);
    if (streamThread_.joinable()) {
        streamThread_.join();
    }

    streamCancel_.store(false, std::memory_order_relaxed);
    streaming_.store(true, std::memory_order_relaxed);

    streamThread_ = std::jthread(
        [this,
         providers = std::move(providers),
         request = std::move(request)](std::stop_token stopToken) {
            ghostcore_ai::StreamCallbacks cbs{};
            cbs.on_provider_active = [this](const std::string& name) {
                pushEvent(AiProviderActiveEvent{name});
            };
            cbs.on_token = [this](std::string_view token) {
                pushEvent(AiTokenEvent{std::string(token)});
            };
            cbs.on_failover = [this](const std::string& from, const std::string& to, int code) {
                pushEvent(AiFailoverEvent{from, to, code});
            };
            cbs.on_complete = [this](const std::string& name) {
                pushEvent(AiCompleteEvent{name});
            };
            cbs.on_error = [this](const std::string& err) {
                pushEvent(AiErrorEvent{err});
            };

            if (stopToken.stop_requested()) {
                streamCancel_.store(true, std::memory_order_relaxed);
            }

            (void)router_.stream_chat(providers, request, cbs, streamCancel_);
            streaming_.store(false, std::memory_order_relaxed);
        });
}

void AiWorker::testFailoverChain(std::vector<ghostcore_ai::ProviderConfig> providers) {
    testCancel_.store(true, std::memory_order_relaxed);
    if (testThread_.joinable()) {
        testThread_.join();
    }

    testCancel_.store(false, std::memory_order_relaxed);
    testingChain_.store(true, std::memory_order_relaxed);

    testThread_ = std::jthread(
        [this, providers = std::move(providers)](std::stop_token stopToken) {
            for (const auto& provider : providers) {
                if (stopToken.stop_requested() ||
                    testCancel_.load(std::memory_order_relaxed)) {
                    break;
                }
                if (!provider.enabled) {
                    continue;
                }
                auto result = router_.test_provider(provider, &testCancel_);
                pushEvent(AiProviderTestEvent{std::move(result)});
            }
            pushEvent(AiChainTestDoneEvent{});
            testingChain_.store(false, std::memory_order_relaxed);
        });
}

void AiWorker::cancel() noexcept {
    streamCancel_.store(true, std::memory_order_relaxed);
}

void AiWorker::shutdown() noexcept {
    streamCancel_.store(true, std::memory_order_relaxed);
    testCancel_.store(true, std::memory_order_relaxed);
    if (streamThread_.joinable()) {
        streamThread_.request_stop();
        streamThread_.join();
    }
    if (testThread_.joinable()) {
        testThread_.request_stop();
        testThread_.join();
    }
    streaming_.store(false, std::memory_order_relaxed);
    testingChain_.store(false, std::memory_order_relaxed);
}

std::vector<AiUiEvent> AiWorker::drainEvents() {
    std::vector<AiUiEvent> drained;
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (queue_.empty()) {
        return drained;
    }
    drained.reserve(queue_.size());
    while (!queue_.empty()) {
        drained.push_back(std::move(queue_.front()));
        queue_.pop_front();
    }
    return drained;
}

void AiWorker::pushEvent(AiUiEvent event) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    queue_.push_back(std::move(event));
}

}  // namespace ghostcore::win32
