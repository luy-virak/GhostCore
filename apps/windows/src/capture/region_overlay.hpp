#pragma once

#include "core/win32_raii.hpp"

#include <Windows.h>

#include <functional>

namespace ghostcore::win32 {

// Full-screen translucent, non-activating, capture-protected region-crop overlay
// triggered by Ctrl+Shift+A.
class RegionOverlay final {
public:
    using RegionSelectedCallback = std::function<void(const RECT& virtualScreenRect)>;

    RegionOverlay() = default;
    ~RegionOverlay() = default;

    RegionOverlay(const RegionOverlay&) = delete;
    RegionOverlay& operator=(const RegionOverlay&) = delete;

    [[nodiscard]] bool start(HINSTANCE instance, RegionSelectedCallback onSelected);
    void cancel() noexcept;

    [[nodiscard]] bool isActive() const noexcept { return active_; }

private:
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void paint(HWND hwnd);

    ScopedWindowClass windowClass_;
    ScopedHwnd hwnd_;

    bool active_ = false;
    bool dragging_ = false;
    int virtualLeft_ = 0;
    int virtualTop_ = 0;
    POINT startClient_{};
    POINT currentClient_{};
    RegionSelectedCallback onSelected_;
};

}  // namespace ghostcore::win32
