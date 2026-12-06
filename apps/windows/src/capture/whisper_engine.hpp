#pragma once

#include "capture/audio_loopback.hpp"

#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace ghostcore::win32 {

struct TranscriptSegment {
    std::chrono::steady_clock::time_point timestamp;
    std::string text;
};

// Offline whisper.cpp transcription engine consuming 3-second 16kHz mono chunks
// from AudioLoopback with lightweight RMS VAD and a rolling 3-minute transcript buffer.
class WhisperEngine final {
public:
    explicit WhisperEngine(AudioLoopback& audioSource);
    ~WhisperEngine();

    WhisperEngine(const WhisperEngine&) = delete;
    WhisperEngine& operator=(const WhisperEngine&) = delete;

    void start(bool includeMic);
    void stop() noexcept;

    [[nodiscard]] bool isRunning() const noexcept {
        return running_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::string statusText() const;
    [[nodiscard]] std::string transcriptLastSeconds(int seconds) const;
    [[nodiscard]] static std::filesystem::path defaultModelsDirectory();
    [[nodiscard]] static std::filesystem::path findModelPath();

private:
    void workerLoop(std::stop_token stopToken);
    void appendSegment(std::string text);
    void setStatus(std::string status);

    AudioLoopback& audioSource_;
    std::jthread workerThread_;
    std::atomic<bool> running_{false};

    mutable std::mutex mutex_;
    std::deque<TranscriptSegment> transcript_;
    std::string status_ = "Audio Off";
};

}  // namespace ghostcore::win32
