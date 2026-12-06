#pragma once

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace ghostcore::win32 {

// Clipboard-free "Arm & Type" engine: stores UTF-16 text privately in RAM and
// replays it via Win32 SendInput(KEYEVENTF_UNICODE) without touching the clipboard.
class ArmedTyper final {
public:
    ArmedTyper() = default;
    ~ArmedTyper();

    ArmedTyper(const ArmedTyper&) = delete;
    ArmedTyper& operator=(const ArmedTyper&) = delete;

    void armUtf8(std::string_view utf8);
    void clear();

    // cadenceMs == 0: Instant mode (0ms/char).
    // cadenceMs > 0:  Natural randomized cadence (e.g. 40ms -> 25..55ms/char).
    void triggerTyping(int cadenceMs);

    void abort() noexcept;
    void shutdown() noexcept;

    [[nodiscard]] bool hasArmedText() const;
    [[nodiscard]] std::size_t armedLength() const;
    [[nodiscard]] bool isTyping() const noexcept {
        return typing_.load(std::memory_order_relaxed);
    }

private:
    static void sendUnicodeChar(wchar_t ch) noexcept;
    static void sendReturnKey() noexcept;
    [[nodiscard]] bool sleepInterruptible(int totalMs) const noexcept;

    mutable std::mutex bufferMutex_;
    std::wstring armedBuffer_;

    std::jthread typingThread_;
    std::atomic<bool> abortFlag_{false};
    std::atomic<bool> typing_{false};
};

}  // namespace ghostcore::win32
