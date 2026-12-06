#pragma once

#include "core/win32_raii.hpp"

#include <Windows.h>
#include <shellapi.h>

#include <functional>

namespace ghostcore::win32 {

struct TrayCallbacks {
    std::function<bool()> isVisible;
    std::function<bool()> isCaptureProtected;
    std::function<bool()> isClickThrough;
    std::function<void()> onToggleVisibility;
    std::function<void()> onToggleCaptureShield;
    std::function<void()> onToggleClickThrough;
    std::function<void()> onResetPosition;
    std::function<void()> onQuit;
};

class TrayIcon final {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    [[nodiscard]] bool create(HINSTANCE instance, TrayCallbacks callbacks);
    void destroy() noexcept;

private:
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void showContextMenu();
    [[nodiscard]] ScopedIcon createProgrammaticIcon() const;

    ScopedWindowClass windowClass_;
    ScopedHwnd messageHwnd_;
    ScopedIcon icon_;
    NOTIFYICONDATAW nid_{};
    bool added_ = false;
    TrayCallbacks callbacks_{};
};

}  // namespace ghostcore::win32
