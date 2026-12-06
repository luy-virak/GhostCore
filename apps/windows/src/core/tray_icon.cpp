#include "core/tray_icon.hpp"

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace ghostcore::win32 {

namespace {

constexpr wchar_t kTrayWindowClassName[] = L"GhostCoreTrayWindowClass";
constexpr UINT kTrayCallbackMsg = WM_APP + 101;
constexpr UINT kTrayIconId = 1;

constexpr UINT kCmdToggleVisibility = 1001;
constexpr UINT kCmdToggleCaptureShield = 1002;
constexpr UINT kCmdToggleClickThrough = 1003;
constexpr UINT kCmdResetPosition = 1004;
constexpr UINT kCmdQuit = 1005;

}  // namespace

TrayIcon::~TrayIcon() {
    destroy();
}

bool TrayIcon::create(HINSTANCE instance, TrayCallbacks callbacks) {
    destroy();
    callbacks_ = std::move(callbacks);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &TrayIcon::staticWndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kTrayWindowClassName;

    if (RegisterClassExW(&wc) == 0) {
        return false;
    }
    windowClass_ = ScopedWindowClass(instance, kTrayWindowClassName);

    HWND created = CreateWindowExW(
        0,
        kTrayWindowClassName,
        L"GhostCoreTrayHost",
        0,
        0,
        0,
        0,
        0,
        nullptr,
        nullptr,
        instance,
        this);

    if (created == nullptr) {
        windowClass_.reset();
        return false;
    }
    messageHwnd_.reset(created);

    icon_ = createProgrammaticIcon();

    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = messageHwnd_.get();
    nid_.uID = kTrayIconId;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = kTrayCallbackMsg;
    nid_.hIcon = icon_ ? icon_.get() : LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid_.szTip, L"GhostCore HUD");

    if (Shell_NotifyIconW(NIM_ADD, &nid_) == FALSE) {
        destroy();
        return false;
    }

    added_ = true;
    return true;
}

void TrayIcon::destroy() noexcept {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
    icon_.reset();
    messageHwnd_.reset();
    windowClass_.reset();
}

ScopedIcon TrayIcon::createProgrammaticIcon() const {
    constexpr int kSize = 32;

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = kSize;
    bi.bV5Height = -kSize;  // top-down DIB
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    ScopedGdiObject<HBITMAP> colorBitmap(CreateDIBSection(
        screenDc,
        reinterpret_cast<const BITMAPINFO*>(&bi),
        DIB_RGB_COLORS,
        &bits,
        nullptr,
        0));
    ReleaseDC(nullptr, screenDc);

    if (!colorBitmap || bits == nullptr) {
        return {};
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    constexpr float kCenter = (kSize - 1) * 0.5f;
    constexpr float kOuterRadius = 14.5f;
    constexpr float kInnerRadius = 6.2f;

    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const float dx = static_cast<float>(x) - kCenter;
            const float dy = static_cast<float>(y) - kCenter;
            const float dist = std::sqrt(dx * dx + dy * dy);

            std::uint32_t argb = 0x00000000u;
            if (dist <= kInnerRadius) {
                // Cyan-teal core (#4DE1C1)
                argb = 0xFF4DE1C1u;
            } else if (dist <= kOuterRadius - 1.2f) {
                // Dark glass body (#14161B)
                argb = 0xFF14161Bu;
            } else if (dist <= kOuterRadius) {
                // Crisp subtle border (#6B7280)
                argb = 0xFF6B7280u;
            }
            pixels[y * kSize + x] = argb;
        }
    }

    ScopedGdiObject<HBITMAP> maskBitmap(CreateBitmap(kSize, kSize, 1, 1, nullptr));
    if (!maskBitmap) {
        return {};
    }

    ICONINFO iconInfo{};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmMask = maskBitmap.get();
    iconInfo.hbmColor = colorBitmap.get();

    return ScopedIcon(CreateIconIndirect(&iconInfo));
}

void TrayIcon::showContextMenu() {
    ScopedMenu menu(CreatePopupMenu());
    if (!menu) {
        return;
    }

    const bool visible = callbacks_.isVisible ? callbacks_.isVisible() : true;
    const bool captureProtected =
        callbacks_.isCaptureProtected ? callbacks_.isCaptureProtected() : true;
    const bool clickThrough =
        callbacks_.isClickThrough ? callbacks_.isClickThrough() : false;

    AppendMenuW(
        menu.get(),
        MF_STRING,
        kCmdToggleVisibility,
        visible ? L"Hide HUD (Ctrl+Shift+M)" : L"Show HUD (Ctrl+Shift+M)");
    AppendMenuW(
        menu.get(),
        MF_STRING | (captureProtected ? MF_CHECKED : MF_UNCHECKED),
        kCmdToggleCaptureShield,
        L"Capture Shield (Ctrl+Shift+H)");
    AppendMenuW(
        menu.get(),
        MF_STRING | (clickThrough ? MF_CHECKED : MF_UNCHECKED),
        kCmdToggleClickThrough,
        L"Ghost Click-Through (Ctrl+Shift+I)");
    AppendMenuW(
        menu.get(),
        MF_STRING,
        kCmdResetPosition,
        L"Reset Position to Top-Center");
    AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu.get(), MF_STRING, kCmdQuit, L"Quit (Ctrl+Shift+Q)");

    POINT cursor{};
    GetCursorPos(&cursor);

    // Activate the hidden tray host window so clicking outside dismisses the popup menu cleanly.
    SetForegroundWindow(messageHwnd_.get());
    const UINT cmd = TrackPopupMenu(
        menu.get(),
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        cursor.x,
        cursor.y,
        0,
        messageHwnd_.get(),
        nullptr);
    PostMessageW(messageHwnd_.get(), WM_NULL, 0, 0);

    switch (cmd) {
        case kCmdToggleVisibility:
            if (callbacks_.onToggleVisibility) {
                callbacks_.onToggleVisibility();
            }
            break;

        case kCmdToggleCaptureShield:
            if (callbacks_.onToggleCaptureShield) {
                callbacks_.onToggleCaptureShield();
            }
            break;

        case kCmdToggleClickThrough:
            if (callbacks_.onToggleClickThrough) {
                callbacks_.onToggleClickThrough();
            }
            break;

        case kCmdResetPosition:
            if (callbacks_.onResetPosition) {
                callbacks_.onResetPosition();
            }
            break;

        case kCmdQuit:
            if (callbacks_.onQuit) {
                callbacks_.onQuit();
            }
            break;

        default:
            break;
    }
}

LRESULT CALLBACK TrayIcon::staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    TrayIcon* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<TrayIcon*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->handleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT TrayIcon::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kTrayCallbackMsg) {
        const UINT event = LOWORD(lParam);
        if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
            showContextMenu();
            return 0;
        }
        if (event == WM_LBUTTONDBLCLK) {
            if (callbacks_.onToggleVisibility) {
                callbacks_.onToggleVisibility();
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace ghostcore::win32
