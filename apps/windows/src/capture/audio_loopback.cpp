#include "capture/audio_loopback.hpp"

#include "core/logger.hpp"
#include "core/win32_raii.hpp"

#include <Windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace ghostcore::win32 {

namespace {

struct CoTaskMemWaveFormatGuard {
    WAVEFORMATEX* ptr = nullptr;
    ~CoTaskMemWaveFormatGuard() noexcept {
        if (ptr != nullptr) {
            CoTaskMemFree(ptr);
        }
    }
};

struct ResamplerState {
    double phase = 0.0;
};

void extractMonoAndResample16k(
    const BYTE* data,
    UINT32 frameCount,
    const WAVEFORMATEX* fmt,
    bool silentFlag,
    ResamplerState& state,
    std::vector<float>& outMono16k) {
    if (frameCount == 0 || fmt == nullptr || fmt->nSamplesPerSec == 0 || fmt->nChannels == 0) {
        return;
    }

    const bool isFloat =
        (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ||
        (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->wBitsPerSample == 32);
    const bool isPcm16 =
        (fmt->wFormatTag == WAVE_FORMAT_PCM && fmt->wBitsPerSample == 16) ||
        (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->wBitsPerSample == 16);

    const UINT32 ch = fmt->nChannels;
    std::vector<float> mono(frameCount, 0.0f);

    if (!silentFlag && data != nullptr) {
        if (isFloat) {
            const auto* fdata = reinterpret_cast<const float*>(data);
            for (UINT32 i = 0; i < frameCount; ++i) {
                float sum = 0.0f;
                for (UINT32 c = 0; c < ch; ++c) {
                    sum += fdata[i * ch + c];
                }
                mono[i] = sum / static_cast<float>(ch);
            }
        } else if (isPcm16) {
            const auto* sdata = reinterpret_cast<const std::int16_t*>(data);
            for (UINT32 i = 0; i < frameCount; ++i) {
                float sum = 0.0f;
                for (UINT32 c = 0; c < ch; ++c) {
                    sum += static_cast<float>(sdata[i * ch + c]) / 32768.0f;
                }
                mono[i] = sum / static_cast<float>(ch);
            }
        }
    }

    const double step =
        static_cast<double>(fmt->nSamplesPerSec) / static_cast<double>(AudioLoopback::kTargetSampleRate);
    double pos = state.phase;

    while (pos < static_cast<double>(frameCount)) {
        const std::size_t idx0 = static_cast<std::size_t>(pos);
        const std::size_t idx1 = std::min(idx0 + 1, static_cast<std::size_t>(frameCount - 1));
        const float frac = static_cast<float>(pos - static_cast<double>(idx0));
        const float sample = mono[idx0] * (1.0f - frac) + mono[idx1] * frac;
        outMono16k.push_back(std::clamp(sample, -1.0f, 1.0f));
        pos += step;
    }

    state.phase = pos - static_cast<double>(frameCount);
}

bool parseSimpleWav(
    const std::vector<std::uint8_t>& wav,
    WAVEFORMATEX& outFmt,
    std::size_t& outDataOffset,
    std::size_t& outDataSize) {
    if (wav.size() < 44 || std::memcmp(wav.data(), "RIFF", 4) != 0 ||
        std::memcmp(wav.data() + 8, "WAVE", 4) != 0) {
        return false;
    }

    std::size_t pos = 12;
    bool hasFmt = false;
    bool hasData = false;
    outFmt = {};

    while (pos + 8 <= wav.size()) {
        const char* id = reinterpret_cast<const char*>(wav.data() + pos);
        std::uint32_t chunkSize = 0;
        std::memcpy(&chunkSize, wav.data() + pos + 4, 4);
        pos += 8;
        if (pos + chunkSize > wav.size()) {
            break;
        }

        if (std::memcmp(id, "fmt ", 4) == 0 && chunkSize >= 16) {
            std::memcpy(&outFmt, wav.data() + pos, 16);
            outFmt.cbSize = 0;
            hasFmt = true;
        } else if (std::memcmp(id, "data", 4) == 0) {
            outDataOffset = pos;
            outDataSize = chunkSize;
            hasData = true;
        }

        pos += chunkSize + (chunkSize & 1u);
    }

    return hasFmt && hasData && outFmt.nSamplesPerSec > 0 && outFmt.nBlockAlign > 0;
}

}  // namespace

void LockFreeAudioRing::push(std::span<const float> samples) noexcept {
    std::size_t w = writePos_.load(std::memory_order_relaxed);
    const std::size_t r = readPos_.load(std::memory_order_acquire);

    for (float s : samples) {
        if ((w - r) >= kCapacity) {
            // Drop oldest by advancing read? Keep SPSC strict: stop pushing when full.
            break;
        }
        buffer_[w & kMask] = s;
        ++w;
    }
    writePos_.store(w, std::memory_order_release);
}

std::size_t LockFreeAudioRing::pop(std::span<float> dst) noexcept {
    std::size_t r = readPos_.load(std::memory_order_relaxed);
    const std::size_t w = writePos_.load(std::memory_order_acquire);
    const std::size_t avail = w - r;
    const std::size_t count = std::min(avail, dst.size());

    for (std::size_t i = 0; i < count; ++i) {
        dst[i] = buffer_[(r + i) & kMask];
    }
    readPos_.store(r + count, std::memory_order_release);
    return count;
}

std::size_t LockFreeAudioRing::available() const noexcept {
    const std::size_t w = writePos_.load(std::memory_order_acquire);
    const std::size_t r = readPos_.load(std::memory_order_acquire);
    return w - r;
}

void LockFreeAudioRing::clear() noexcept {
    const std::size_t w = writePos_.load(std::memory_order_acquire);
    readPos_.store(w, std::memory_order_release);
}

AudioLoopback::~AudioLoopback() {
    stop();
}

void AudioLoopback::start(bool includeMicrophone) {
    stop();
    ring_.clear();
    running_.store(true, std::memory_order_relaxed);

    captureThread_ = std::jthread([this, includeMicrophone](std::stop_token stopToken) {
        captureLoop(stopToken, includeMicrophone);
        running_.store(false, std::memory_order_relaxed);
    });
}

void AudioLoopback::stop() noexcept {
    if (captureThread_.joinable()) {
        captureThread_.request_stop();
        captureThread_.join();
    }
    running_.store(false, std::memory_order_relaxed);
}

void AudioLoopback::captureLoop(std::stop_token stopToken, bool includeMic) {
    const ScopedCom comGuard(COINIT_MULTITHREADED);
    if (!comGuard.ok()) {
        return;
    }

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            IID_PPV_ARGS(enumerator.GetAddressOf())))) {
        Logger::warn("WASAPI: Failed to create IMMDeviceEnumerator.");
        return;
    }

    // 1) Default render endpoint for Loopback capture
    Microsoft::WRL::ComPtr<IMMDevice> renderDevice;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(
            eRender, eConsole, renderDevice.GetAddressOf()))) {
        Logger::warn("WASAPI: No default audio render endpoint found.");
        return;
    }

    Microsoft::WRL::ComPtr<IAudioClient> loopbackClient;
    if (FAILED(renderDevice->Activate(
            __uuidof(IAudioClient),
            CLSCTX_ALL,
            nullptr,
            reinterpret_cast<void**>(loopbackClient.GetAddressOf())))) {
        return;
    }

    WAVEFORMATEX* rawLoopFmt = nullptr;
    if (FAILED(loopbackClient->GetMixFormat(&rawLoopFmt)) || rawLoopFmt == nullptr) {
        return;
    }
    const CoTaskMemWaveFormatGuard loopFmtGuard{rawLoopFmt};

    constexpr REFERENCE_TIME kBufferDuration = 10000000;  // 1 second
    if (FAILED(loopbackClient->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK,
            kBufferDuration,
            0,
            rawLoopFmt,
            nullptr))) {
        Logger::warn("WASAPI: Loopback client Initialize failed.");
        return;
    }

    Microsoft::WRL::ComPtr<IAudioCaptureClient> loopbackCapture;
    if (FAILED(loopbackClient->GetService(IID_PPV_ARGS(loopbackCapture.GetAddressOf())))) {
        return;
    }

    // 2) Optional microphone capture endpoint
    Microsoft::WRL::ComPtr<IAudioClient> micClient;
    Microsoft::WRL::ComPtr<IAudioCaptureClient> micCapture;
    WAVEFORMATEX* rawMicFmt = nullptr;
    CoTaskMemWaveFormatGuard micFmtGuard{};

    if (includeMic) {
        Microsoft::WRL::ComPtr<IMMDevice> micDevice;
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(
                eCapture, eConsole, micDevice.GetAddressOf())) &&
            SUCCEEDED(micDevice->Activate(
                __uuidof(IAudioClient),
                CLSCTX_ALL,
                nullptr,
                reinterpret_cast<void**>(micClient.GetAddressOf()))) &&
            SUCCEEDED(micClient->GetMixFormat(&rawMicFmt)) &&
            rawMicFmt != nullptr) {
            micFmtGuard.ptr = rawMicFmt;
            if (SUCCEEDED(micClient->Initialize(
                    AUDCLNT_SHAREMODE_SHARED,
                    0,
                    kBufferDuration,
                    0,
                    rawMicFmt,
                    nullptr)) &&
                SUCCEEDED(micClient->GetService(IID_PPV_ARGS(micCapture.GetAddressOf())))) {
                (void)micClient->Start();
            } else {
                micCapture.Reset();
                micClient.Reset();
            }
        }
    }

    if (FAILED(loopbackClient->Start())) {
        if (micClient) {
            (void)micClient->Stop();
        }
        return;
    }

    ResamplerState loopResampler{};
    ResamplerState micResampler{};
    std::vector<float> loopMono16k;
    std::vector<float> micMono16k;
    loopMono16k.reserve(4096);
    micMono16k.reserve(4096);

    while (!stopToken.stop_requested()) {
        loopMono16k.clear();
        micMono16k.clear();

        UINT32 packetFrames = 0;
        while (SUCCEEDED(loopbackCapture->GetNextPacketSize(&packetFrames)) && packetFrames > 0) {
            BYTE* data = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            if (FAILED(loopbackCapture->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr))) {
                break;
            }
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            extractMonoAndResample16k(
                data, numFrames, rawLoopFmt, silent, loopResampler, loopMono16k);
            (void)loopbackCapture->ReleaseBuffer(numFrames);
        }

        if (micCapture) {
            UINT32 micPacket = 0;
            while (SUCCEEDED(micCapture->GetNextPacketSize(&micPacket)) && micPacket > 0) {
                BYTE* data = nullptr;
                UINT32 numFrames = 0;
                DWORD flags = 0;
                if (FAILED(micCapture->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr))) {
                    break;
                }
                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                extractMonoAndResample16k(
                    data, numFrames, rawMicFmt, silent, micResampler, micMono16k);
                (void)micCapture->ReleaseBuffer(numFrames);
            }
        }

        if (!loopMono16k.empty() || !micMono16k.empty()) {
            const std::size_t outLen = std::max(loopMono16k.size(), micMono16k.size());
            if (loopMono16k.size() < outLen) {
                loopMono16k.resize(outLen, 0.0f);
            }
            for (std::size_t i = 0; i < micMono16k.size(); ++i) {
                loopMono16k[i] = std::clamp(loopMono16k[i] + micMono16k[i], -1.0f, 1.0f);
            }
            ring_.push(loopMono16k);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }

    (void)loopbackClient->Stop();
    if (micClient) {
        (void)micClient->Stop();
    }
}

WasapiWavPlayer::~WasapiWavPlayer() {
    stop();
}

void WasapiWavPlayer::playWavAsync(std::vector<std::uint8_t> wavBytes) {
    stop();
    if (wavBytes.empty()) {
        return;
    }

    cancel_.store(false, std::memory_order_relaxed);
    playThread_ = std::jthread([this, wav = std::move(wavBytes)](std::stop_token stopToken) {
        WAVEFORMATEX wavFmt{};
        std::size_t dataOffset = 0;
        std::size_t dataSize = 0;
        if (!parseSimpleWav(wav, wavFmt, dataOffset, dataSize)) {
            return;
        }

        const ScopedCom comGuard(COINIT_MULTITHREADED);
        if (!comGuard.ok()) {
            return;
        }

        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        Microsoft::WRL::ComPtr<IMMDevice> device;
        Microsoft::WRL::ComPtr<IAudioClient> client;
        if (FAILED(CoCreateInstance(
                __uuidof(MMDeviceEnumerator),
                nullptr,
                CLSCTX_ALL,
                IID_PPV_ARGS(enumerator.GetAddressOf()))) ||
            FAILED(enumerator->GetDefaultAudioEndpoint(
                eRender, eConsole, device.GetAddressOf())) ||
            FAILED(device->Activate(
                __uuidof(IAudioClient),
                CLSCTX_ALL,
                nullptr,
                reinterpret_cast<void**>(client.GetAddressOf())))) {
            return;
        }

        constexpr DWORD kStreamFlags =
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (FAILED(client->Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                kStreamFlags,
                2000000,  // 200ms buffer
                0,
                &wavFmt,
                nullptr))) {
            return;
        }

        UINT32 bufferFrames = 0;
        Microsoft::WRL::ComPtr<IAudioRenderClient> renderClient;
        if (FAILED(client->GetBufferSize(&bufferFrames)) ||
            FAILED(client->GetService(IID_PPV_ARGS(renderClient.GetAddressOf()))) ||
            FAILED(client->Start())) {
            return;
        }

        const std::size_t totalFrames = dataSize / wavFmt.nBlockAlign;
        std::size_t cursorFrame = 0;

        while (cursorFrame < totalFrames && !stopToken.stop_requested() &&
               !cancel_.load(std::memory_order_relaxed)) {
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) {
                break;
            }
            const UINT32 availFrames =
                (bufferFrames > padding) ? (bufferFrames - padding) : 0;
            if (availFrames == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }

            const UINT32 toWrite = static_cast<UINT32>(
                std::min<std::size_t>(availFrames, totalFrames - cursorFrame));
            BYTE* dst = nullptr;
            if (FAILED(renderClient->GetBuffer(toWrite, &dst))) {
                break;
            }

            const std::size_t byteOffset = dataOffset + cursorFrame * wavFmt.nBlockAlign;
            std::memcpy(dst, wav.data() + byteOffset, static_cast<std::size_t>(toWrite) * wavFmt.nBlockAlign);
            (void)renderClient->ReleaseBuffer(toWrite, 0);
            cursorFrame += toWrite;
        }

        // Let tail drain briefly unless cancelled
        for (int i = 0; i < 15 && !stopToken.stop_requested() &&
                        !cancel_.load(std::memory_order_relaxed);
             ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        (void)client->Stop();
    });
}

void WasapiWavPlayer::stop() noexcept {
    cancel_.store(true, std::memory_order_relaxed);
    if (playThread_.joinable()) {
        playThread_.request_stop();
        playThread_.join();
    }
}

}  // namespace ghostcore::win32
