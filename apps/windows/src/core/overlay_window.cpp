#include "core/overlay_window.hpp"

#include <dwmapi.h>

#include <utility>

namespace ghostcore::win32 {

namespace {

constexpr wchar_t kOverlayWindowClassName[] = L"GhostCoreOverlayWindowClass";
constexpr wchar_t kOverlayWindowTitle[] = L"GhostCore HUD";

}  // namespace

bool OverlayWindow::create(HINSTANCE instance, int width, int height) {
    width_ = width;
    height_ = height;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &OverlayWindow::staticWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kOverlayWindowClassName;

    if (RegisterClassExW(&wc) == 0) {
        return false;
    }
    windowClass_ = ScopedWindowClass(instance, kOverlayWindowClassName);

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    const DWORD style = WS_POPUP;

    HWND created = CreateWindowExW(
        exStyle,
        kOverlayWindowClassName,
        kOverlayWindowTitle,
        style,
        0,
        0,
        width_,
        height_,
        nullptr,
        nullptr,
        instance,
        this);

    if (created == nullptr) {
        windowClass_.reset();
        return false;
    }

    hwnd_.reset(created);

    // WS_EX_LAYERED requires SetLayeredWindowAttributes so the window is visible,
    // while DwmExtendFrameIntoClientArea({-1}) enables true per-pixel alpha from DX11.
    SetLayeredWindowAttributes(hwnd_.get(), 0, 255, LWA_ALPHA);

    const MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd_.get(), &margins);

    resetPositionToTopCenter();

    // Enable capture protection by default (cached to avoid redundant DWM calls).
    setCaptureProtected(true);
    setVisible(true);

    return true;
}

void OverlayWindow::setMessageHook(MessageHook hook) {
    messageHook_ = std::move(hook);
}

void OverlayWindow::setResizeCallback(ResizeCallback callback) {
    resizeCallback_ = std::move(callback);
}

void OverlayWindow::setMoveCallback(MoveCallback callback) {
    moveCallback_ = std::move(callback);
}

void OverlayWindow::setCloseCallback(CloseCallback callback) {
    closeCallback_ = std::move(callback);
}

void OverlayWindow::setCaptureProtected(bool enabled) {
    captureProtected_ = enabled;
    if (!hwnd_) {
        return;
    }
    if (appliedCaptureProtected_.has_value() && *appliedCaptureProtected_ == enabled) {
        return;
    }

    const DWORD affinity = enabled ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE;
    if (SetWindowDisplayAffinity(hwnd_.get(), affinity) != FALSE) {
        appliedCaptureProtected_ = enabled;
    }
}

void OverlayWindow::setClickThrough(bool enabled) {
    if (clickThrough_ == enabled) {
        return;
    }
    clickThrough_ = enabled;
    if (!hwnd_) {
        return;
    }

    // While in Quick-Type mode, defer enabling click-through until Quick-Type exits,
    // but always allow disabling click-through immediately.
    if (enabled && quickTypeMode_) {
        return;
    }

    if (enabled) {
        applyExStyleFlags(WS_EX_TRANSPARENT, 0);
    } else {
        applyExStyleFlags(0, WS_EX_TRANSPARENT);
    }

    // Propagate click-through cleanly to child HWNDs (e.g., Edge WebView2 host windows)
    // and force DWM to refresh hit-testing immediately.
    struct ChildToggle {
        bool clickThrough;
    } ctx{enabled};
    EnumChildWindows(
        hwnd_.get(),
        [](HWND child, LPARAM lParam) -> BOOL {
            const auto* state = reinterpret_cast<const ChildToggle*>(lParam);
            const LONG_PTR ex = GetWindowLongPtrW(child, GWL_EXSTYLE);
            const LONG_PTR updated =
                state->clickThrough ? (ex | WS_EX_TRANSPARENT) : (ex & ~WS_EX_TRANSPARENT);
            if (updated != ex) {
                SetWindowLongPtrW(child, GWL_EXSTYLE, updated);
            }
            EnableWindow(child, state->clickThrough ? FALSE : TRUE);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    SetWindowPos(
        hwnd_.get(),
        HWND_TOPMOST,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void OverlayWindow::setVisible(bool visible) {
    if (!hwnd_) {
        visible_ = visible;
        return;
    }
    if (visible_ == visible && IsWindowVisible(hwnd_.get()) == (visible ? TRUE : FALSE)) {
        return;
    }

    visible_ = visible;
    if (visible_) {
        ShowWindow(hwnd_.get(), SW_SHOWNOACTIVATE);
        SetWindowPos(
            hwnd_.get(),
            HWND_TOPMOST,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        if (quickTypeMode_) {
            setQuickTypeMode(false);
        }
        endDrag();
        ShowWindow(hwnd_.get(), SW_HIDE);
    }
}

void OverlayWindow::setQuickTypeMode(bool enabled) {
    if (!hwnd_ || quickTypeMode_ == enabled) {
        return;
    }

    quickTypeMode_ = enabled;

    if (quickTypeMode_) {
        if (!visible_) {
            setVisible(true);
        }

        const HWND currentForeground = GetForegroundWindow();
        if (currentForeground != nullptr && currentForeground != hwnd_.get()) {
            previousForegroundHwnd_ = currentForeground;
        }

        // Temporarily allow focus and mouse/keyboard input.
        applyExStyleFlags(0, WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
        SetWindowPos(
            hwnd_.get(),
            HWND_TOPMOST,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
        SetForegroundWindow(hwnd_.get());
        SetFocus(hwnd_.get());
    } else {
        // Restore non-activating style (and click-through if it was enabled).
        const LONG_PTR addFlags = WS_EX_NOACTIVATE | (clickThrough_ ? WS_EX_TRANSPARENT : 0);
        applyExStyleFlags(addFlags, 0);
        SetWindowPos(
            hwnd_.get(),
            HWND_TOPMOST,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);

        if (previousForegroundHwnd_ != nullptr && IsWindow(previousForegroundHwnd_)) {
            SetForegroundWindow(previousForegroundHwnd_);
        }
        previousForegroundHwnd_ = nullptr;
    }
}

void OverlayWindow::resetPositionToTopCenter() {
    if (!hwnd_) {
        return;
    }

    RECT workArea{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0)) {
        workArea.left = 0;
        workArea.top = 0;
        workArea.right = GetSystemMetrics(SM_CXSCREEN);
        workArea.bottom = GetSystemMetrics(SM_CYSCREEN);
    }

    const int workWidth = workArea.right - workArea.left;
    const int posX = workArea.left + (workWidth - width_) / 2;
    const int posY = workArea.top + 24;

    SetWindowPos(
        hwnd_.get(),
        HWND_TOPMOST,
        posX,
        posY,
        width_,
        height_,
        SWP_NOACTIVATE);
}

void OverlayWindow::beginDrag() noexcept {
    if (!hwnd_) {
        return;
    }
    RECT rect{};
    if (!GetWindowRect(hwnd_.get(), &rect)) {
        return;
    }
    if (!GetCursorPos(&dragStartCursor_)) {
        return;
    }
    dragStartWindow_.x = rect.left;
    dragStartWindow_.y = rect.top;
    dragging_ = true;
}

void OverlayWindow::updateDrag() noexcept {
    if (!hwnd_ || !dragging_) {
        return;
    }
    if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0) {
        endDrag();
        return;
    }
    updateDragFromCursor();
}

void OverlayWindow::updateDragFromCursor() noexcept {
    if (!hwnd_ || !dragging_) {
        return;
    }

    POINT cursor{};
    if (!GetCursorPos(&cursor)) {
        return;
    }

    const int newX = dragStartWindow_.x + (cursor.x - dragStartCursor_.x);
    const int newY = dragStartWindow_.y + (cursor.y - dragStartCursor_.y);

    SetWindowPos(
        hwnd_.get(),
        nullptr,
        newX,
        newY,
        0,
        0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void OverlayWindow::endDrag() noexcept {
    dragging_ = false;
}

void OverlayWindow::applyExStyleFlags(LONG_PTR addFlags, LONG_PTR removeFlags) {
    if (!hwnd_) {
        return;
    }
    const LONG_PTR current = GetWindowLongPtrW(hwnd_.get(), GWL_EXSTYLE);
    const LONG_PTR updated = (current | addFlags) & ~removeFlags;
    if (updated != current) {
        SetWindowLongPtrW(hwnd_.get(), GWL_EXSTYLE, updated);
    }
}

LRESULT CALLBACK OverlayWindow::staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<OverlayWindow*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->handleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayWindow::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) {
        return quickTypeMode_ ? MA_ACTIVATE : MA_NOACTIVATE;
    }

    if (messageHook_) {
        if (const LRESULT hookResult = messageHook_(hwnd, msg, wParam, lParam); hookResult != 0) {
            return hookResult;
        }
    }

    switch (msg) {
        case WM_NCACTIVATE:
            if (!quickTypeMode_ && wParam != FALSE) {
                return FALSE;
            }
            break;

        case WM_MOVE:
            if (moveCallback_) {
                moveCallback_();
            }
            return 0;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                const auto newWidth = static_cast<std::uint32_t>(LOWORD(lParam));
                const auto newHeight = static_cast<std::uint32_t>(HIWORD(lParam));
                width_ = static_cast<int>(newWidth);
                height_ = static_cast<int>(newHeight);
                if (resizeCallback_ && newWidth > 0 && newHeight > 0) {
                    resizeCallback_(newWidth, newHeight);
                }
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_CLOSE:
            if (closeCallback_) {
                closeCallback_();
            } else {
                PostQuitMessage(0);
            }
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace ghostcore::win32
