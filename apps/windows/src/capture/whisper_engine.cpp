#include "capture/whisper_engine.hpp"

#include "core/logger.hpp"

#include <Windows.h>
#include <ShlObj.h>

#if defined(GHOSTCORE_ENABLE_WHISPER)
#include <whisper.h>
#endif

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace ghostcore::win32 {

namespace {

constexpr int kChunkSeconds = 3;
constexpr std::size_t kChunkSamples =
    static_cast<std::size_t>(AudioLoopback::kTargetSampleRate) * kChunkSeconds;
constexpr float kVadRmsThreshold = 0.008f;
constexpr int kRollingWindowSeconds = 180;  // 3-minute rolling buffer

float computeRms(const std::vector<float>& samples) noexcept {
    if (samples.empty()) {
        return 0.0f;
    }
    double sumSq = 0.0;
    for (float s : samples) {
        sumSq += static_cast<double>(s) * static_cast<double>(s);
    }
    return static_cast<float>(std::sqrt(sumSq / static_cast<double>(samples.size())));
}

std::string trimWhitespace(std::string s) {
    auto isSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && isSpace(static_cast<unsigned char>(s.front()))) {
        s.erase(s.begin());
    }
    while (!s.empty() && isSpace(static_cast<unsigned char>(s.back()))) {
        s.pop_back();
    }
    return s;
}

}  // namespace

WhisperEngine::WhisperEngine(AudioLoopback& audioSource) : audioSource_(audioSource) {}

WhisperEngine::~WhisperEngine() {
    stop();
}

std::filesystem::path WhisperEngine::defaultModelsDirectory() {
    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) &&
        appDataPath != nullptr) {
        const std::filesystem::path dir =
            std::filesystem::path(appDataPath) / L"GhostCore" / L"models";
        CoTaskMemFree(appDataPath);
        return dir;
    }
    return std::filesystem::current_path() / L"models";
}

std::filesystem::path WhisperEngine::findModelPath() {
    const auto dir = defaultModelsDirectory();
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        return {};
    }

    const auto preferred = dir / L"ggml-base.en.bin";
    if (std::filesystem::exists(preferred, ec)) {
        return preferred;
    }

    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == L".bin") {
            return entry.path();
        }
    }
    return {};
}

void WhisperEngine::start(bool includeMic) {
    stop();

    audioSource_.start(includeMic);
    running_.store(true, std::memory_order_relaxed);
    setStatus("Listening (16kHz WASAPI)...");

    workerThread_ = std::jthread([this](std::stop_token stopToken) {
        workerLoop(stopToken);
        running_.store(false, std::memory_order_relaxed);
    });
}

void WhisperEngine::stop() noexcept {
    if (workerThread_.joinable()) {
        workerThread_.request_stop();
        workerThread_.join();
    }
    audioSource_.stop();
    running_.store(false, std::memory_order_relaxed);
    setStatus("Audio Off");
}

std::string WhisperEngine::statusText() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

std::string WhisperEngine::transcriptLastSeconds(int seconds) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (transcript_.empty()) {
        return {};
    }

    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(seconds);
    std::string combined;
    for (const auto& seg : transcript_) {
        if (seg.timestamp >= cutoff) {
            if (!combined.empty()) {
                combined.push_back(' ');
            }
            combined.append(seg.text);
        }
    }
    return combined;
}

void WhisperEngine::appendSegment(std::string text) {
    text = trimWhitespace(std::move(text));
    if (text.empty()) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto cutoff = now - std::chrono::seconds(kRollingWindowSeconds);

    std::lock_guard<std::mutex> lock(mutex_);
    transcript_.push_back(TranscriptSegment{now, std::move(text)});
    while (!transcript_.empty() && transcript_.front().timestamp < cutoff) {
        transcript_.pop_front();
    }
}

void WhisperEngine::setStatus(std::string status) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = std::move(status);
}

void WhisperEngine::workerLoop(std::stop_token stopToken) {
#if defined(GHOSTCORE_ENABLE_WHISPER)
    const auto modelPath = findModelPath();
    if (modelPath.empty()) {
        setStatus("Place ggml-base.en.bin in %APPDATA%\\GhostCore\\models\\");
        Logger::warn("WhisperEngine: No .bin model found in %APPDATA%\\GhostCore\\models.");
        while (!stopToken.stop_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return;
    }

    whisper_context_params cparams = whisper_context_default_params();
    const std::string modelPathUtf8 = modelPath.string();
    whisper_context* ctx = whisper_init_from_file_with_params(modelPathUtf8.c_str(), cparams);
    if (ctx == nullptr) {
        setStatus("Failed to load Whisper model.");
        Logger::error("WhisperEngine: whisper_init_from_file_with_params failed.");
        return;
    }

    struct WhisperCtxGuard {
        whisper_context* ptr = nullptr;
        ~WhisperCtxGuard() noexcept {
            if (ptr != nullptr) {
                whisper_free(ptr);
            }
        }
    } ctxGuard{ctx};

    setStatus("Live Audio Active (" + modelPath.filename().string() + ")");
    Logger::info("WhisperEngine: Loaded model " + modelPath.filename().string());

    std::vector<float> chunk(kChunkSamples, 0.0f);
    std::size_t filled = 0;

    while (!stopToken.stop_requested()) {
        const std::size_t popped = audioSource_.popSamples(
            std::span<float>(chunk.data() + filled, kChunkSamples - filled));
        filled += popped;

        if (filled < kChunkSamples) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            continue;
        }

        filled = 0;

        // Lightweight RMS Voice Activity Detection: skip silence.
        if (computeRms(chunk) < kVadRmsThreshold) {
            continue;
        }

        whisper_full_params wparams = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        wparams.print_progress = false;
        wparams.print_special = false;
        wparams.print_realtime = false;
        wparams.print_timestamps = false;
        wparams.single_segment = true;
        wparams.no_context = true;
        wparams.n_threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency() / 2));

        if (whisper_full(ctx, wparams, chunk.data(), static_cast<int>(chunk.size())) == 0) {
            const int nSegments = whisper_full_n_segments(ctx);
            for (int i = 0; i < nSegments; ++i) {
                const char* segText = whisper_full_get_segment_text(ctx, i);
                if (segText != nullptr) {
                    appendSegment(segText);
                }
            }
        }
    }
#else
    setStatus("Built with GHOSTCORE_ENABLE_WHISPER=OFF");
    while (!stopToken.stop_requested()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
#endif
}

}  // namespace ghostcore::win32
