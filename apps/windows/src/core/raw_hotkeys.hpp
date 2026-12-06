#pragma once

#include "core/win32_raii.hpp"

#include <Windows.h>

#include <array>
#include <functional>

namespace ghostcore::win32 {

struct HotkeyCallbacks {
    std::function<void()> onToggleCaptureProtection;  // Ctrl+Shift+H
    std::function<void()> onToggleClickThrough;       // Ctrl+Shift+I
    std::function<void()> onToggleVisibility;         // Ctrl+Shift+M
    std::function<void()> onToggleQuickType;          // Ctrl+Shift+Space
    std::function<void()> onCaptureFullScreen;        // Ctrl+Shift+S
    std::function<void()> onCaptureRegion;            // Ctrl+Shift+A
    std::function<void()> onTypeArmedText;            // Ctrl+Shift+V
    std::function<void()> onAbortTyping;              // Ctrl+Shift+X
    std::function<void()> onEscapePressed;            // Esc (abort typing / cancel crop)
    std::function<void()> onQuit;                     // Ctrl+Shift+Q
};

class RawHotkeys final {
public:
    RawHotkeys() = default;
    ~RawHotkeys();

    RawHotkeys(const RawHotkeys&) = delete;
    RawHotkeys& operator=(const RawHotkeys&) = delete;

    [[nodiscard]] bool start(HINSTANCE instance, HotkeyCallbacks callbacks);
    void stop() noexcept;

private:
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void handleRawInput(HRAWINPUT rawInputHandle);

    ScopedWindowClass windowClass_;
    ScopedHwnd messageHwnd_;
    bool registered_ = false;
    HotkeyCallbacks callbacks_{};

    // Tracks key-down state per virtual key (0..255) to suppress OS key-repeat triggers.
    std::array<bool, 256> keyDownState_{};
};

}  // namespace ghostcore::win32
