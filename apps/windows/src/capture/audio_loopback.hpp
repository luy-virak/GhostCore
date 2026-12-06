#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <thread>
#include <vector>

namespace ghostcore::win32 {

// Single-Producer Single-Consumer lock-free ring buffer for 16 kHz mono float PCM.
class LockFreeAudioRing final {
public:
    static constexpr std::size_t kCapacity = 1u << 19;  // 524,288 samples (~32.7s @ 16kHz)
    static constexpr std::size_t kMask = kCapacity - 1u;

    LockFreeAudioRing() : buffer_(kCapacity, 0.0f) {}

    void push(std::span<const float> samples) noexcept;
    [[nodiscard]] std::size_t pop(std::span<float> dst) noexcept;
    [[nodiscard]] std::size_t available() const noexcept;
    void clear() noexcept;

private:
    std::vector<float> buffer_;
    std::atomic<std::size_t> writePos_{0};
    std::atomic<std::size_t> readPos_{0};
};

// Windows WASAPI Loopback (+ optional microphone mixing) capturing system audio
// and resampling cleanly to 16 kHz mono float32 into a lock-free ring buffer.
class AudioLoopback final {
public:
    static constexpr int kTargetSampleRate = 16000;

    AudioLoopback() = default;
    ~AudioLoopback();

    AudioLoopback(const AudioLoopback&) = delete;
    AudioLoopback& operator=(const AudioLoopback&) = delete;

    void start(bool includeMicrophone);
    void stop() noexcept;

    [[nodiscard]] bool isRunning() const noexcept {
        return running_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::size_t availableSamples() const noexcept {
        return ring_.available();
    }
    [[nodiscard]] std::size_t popSamples(std::span<float> dst) noexcept {
        return ring_.pop(dst);
    }

private:
    void captureLoop(std::stop_token stopToken, bool includeMic);

    LockFreeAudioRing ring_;
    std::jthread captureThread_;
    std::atomic<bool> running_{false};
};

// Lightweight WASAPI WAV audio player for local $0 TTS playback (zero temp files).
class WasapiWavPlayer final {
public:
    WasapiWavPlayer() = default;
    ~WasapiWavPlayer();

    WasapiWavPlayer(const WasapiWavPlayer&) = delete;
    WasapiWavPlayer& operator=(const WasapiWavPlayer&) = delete;

    void playWavAsync(std::vector<std::uint8_t> wavBytes);
    void stop() noexcept;

private:
    std::jthread playThread_;
    std::atomic<bool> cancel_{false};
};

}  // namespace ghostcore::win32
