#pragma once

#include "core/win32_raii.hpp"

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <optional>

namespace ghostcore::win32 {

class OverlayWindow final {
public:
    using MessageHook = std::function<LRESULT(HWND, UINT, WPARAM, LPARAM)>;
    using ResizeCallback = std::function<void(std::uint32_t width, std::uint32_t height)>;
    using MoveCallback = std::function<void()>;
    using CloseCallback = std::function<void()>;

    OverlayWindow() = default;
    ~OverlayWindow() = default;

    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    [[nodiscard]] bool create(HINSTANCE instance, int width, int height);

    void setMessageHook(MessageHook hook);
    void setResizeCallback(ResizeCallback callback);
    void setMoveCallback(MoveCallback callback);
    void setCloseCallback(CloseCallback callback);

    void setCaptureProtected(bool enabled);
    void setClickThrough(bool enabled);
    void setVisible(bool visible);
    void setQuickTypeMode(bool enabled);
    void resetPositionToTopCenter();

    // Custom frameless dragging without activating the window.
    void beginDrag() noexcept;
    void updateDrag() noexcept;
    void updateDragFromCursor() noexcept;
    void endDrag() noexcept;
    [[nodiscard]] bool isDragging() const noexcept { return dragging_; }

    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_.get(); }
    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    [[nodiscard]] bool isCaptureProtected() const noexcept { return captureProtected_; }
    [[nodiscard]] bool isClickThrough() const noexcept { return clickThrough_; }
    [[nodiscard]] bool isVisible() const noexcept { return visible_; }
    [[nodiscard]] bool isQuickTypeMode() const noexcept { return quickTypeMode_; }

private:
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void applyExStyleFlags(LONG_PTR addFlags, LONG_PTR removeFlags);

    ScopedWindowClass windowClass_;
    ScopedHwnd hwnd_;

    int width_ = 0;
    int height_ = 0;

    bool visible_ = false;
    bool captureProtected_ = true;
    std::optional<bool> appliedCaptureProtected_;
    bool clickThrough_ = false;
    bool quickTypeMode_ = false;
    HWND previousForegroundHwnd_ = nullptr;

    bool dragging_ = false;
    POINT dragStartCursor_{};
    POINT dragStartWindow_{};

    MessageHook messageHook_;
    ResizeCallback resizeCallback_;
    MoveCallback moveCallback_;
    CloseCallback closeCallback_;
};

}  // namespace ghostcore::win32
