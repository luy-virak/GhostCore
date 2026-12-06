#include "capture/region_overlay.hpp"

#include <algorithm>
#include <utility>

namespace ghostcore::win32 {

namespace {

constexpr wchar_t kRegionOverlayClassName[] = L"GhostCoreRegionCropOverlayClass";

}  // namespace

bool RegionOverlay::start(HINSTANCE instance, RegionSelectedCallback onSelected) {
    cancel();
    onSelected_ = std::move(onSelected);

    virtualLeft_ = GetSystemMetrics(SM_XVIRTUALSCREEN);
    virtualTop_ = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int virtualW = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int virtualH = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &RegionOverlay::staticWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = kRegionOverlayClassName;

    if (RegisterClassExW(&wc) == 0) {
        return false;
    }
    windowClass_ = ScopedWindowClass(instance, kRegionOverlayClassName);

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    HWND created = CreateWindowExW(
        exStyle,
        kRegionOverlayClassName,
        L"GhostCore Region Crop",
        WS_POPUP,
        virtualLeft_,
        virtualTop_,
        virtualW,
        virtualH,
        nullptr,
        nullptr,
        instance,
        this);

    if (created == nullptr) {
        windowClass_.reset();
        return false;
    }

    hwnd_.reset(created);

    // Translucent dark veil + capture-protected so the overlay never appears in screenshots.
    SetLayeredWindowAttributes(hwnd_.get(), 0, 110, LWA_ALPHA);
    SetWindowDisplayAffinity(hwnd_.get(), WDA_EXCLUDEFROMCAPTURE);

    ShowWindow(hwnd_.get(), SW_SHOWNOACTIVATE);
    SetWindowPos(
        hwnd_.get(),
        HWND_TOPMOST,
        virtualLeft_,
        virtualTop_,
        virtualW,
        virtualH,
        SWP_NOACTIVATE);

    active_ = true;
    dragging_ = false;
    return true;
}

void RegionOverlay::cancel() noexcept {
    dragging_ = false;
    active_ = false;
    if (hwnd_) {
        ReleaseCapture();
        hwnd_.reset();
    }
    windowClass_.reset();
}

LRESULT CALLBACK RegionOverlay::staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    RegionOverlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<RegionOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<RegionOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->handleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT RegionOverlay::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_LBUTTONDOWN:
            dragging_ = true;
            startClient_.x = static_cast<short>(LOWORD(lParam));
            startClient_.y = static_cast<short>(HIWORD(lParam));
            currentClient_ = startClient_;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

        case WM_MOUSEMOVE:
            if (dragging_) {
                currentClient_.x = static_cast<short>(LOWORD(lParam));
                currentClient_.y = static_cast<short>(HIWORD(lParam));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONUP:
            if (dragging_) {
                currentClient_.x = static_cast<short>(LOWORD(lParam));
                currentClient_.y = static_cast<short>(HIWORD(lParam));
                dragging_ = false;
                ReleaseCapture();

                RECT selected{};
                selected.left = virtualLeft_ + std::min(startClient_.x, currentClient_.x);
                selected.right = virtualLeft_ + std::max(startClient_.x, currentClient_.x);
                selected.top = virtualTop_ + std::min(startClient_.y, currentClient_.y);
                selected.bottom = virtualTop_ + std::max(startClient_.y, currentClient_.y);

                auto callback = std::move(onSelected_);
                cancel();

                if (callback &&
                    (selected.right - selected.left) >= 8 &&
                    (selected.bottom - selected.top) >= 8) {
                    callback(selected);
                }
            }
            return 0;

        case WM_RBUTTONUP:
            cancel();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            paint(hwnd);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RegionOverlay::paint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    if (hdc == nullptr) {
        return;
    }

    RECT client{};
    GetClientRect(hwnd, &client);

    ScopedGdiObject<HBRUSH> bgBrush(CreateSolidBrush(RGB(14, 16, 22)));
    FillRect(hdc, &client, bgBrush.get());

    if (dragging_) {
        RECT sel{};
        sel.left = std::min(startClient_.x, currentClient_.x);
        sel.right = std::max(startClient_.x, currentClient_.x);
        sel.top = std::min(startClient_.y, currentClient_.y);
        sel.bottom = std::max(startClient_.y, currentClient_.y);

        ScopedGdiObject<HBRUSH> fillBrush(CreateSolidBrush(RGB(36, 92, 108)));
        FillRect(hdc, &sel, fillBrush.get());

        ScopedGdiObject<HPEN> borderPen(CreatePen(PS_SOLID, 2, RGB(77, 225, 193)));
        HGDIOBJ oldPen = SelectObject(hdc, borderPen.get());
        HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, sel.left, sel.top, sel.right, sel.bottom);
        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);
    }

    EndPaint(hwnd, &ps);
}

}  // namespace ghostcore::win32
