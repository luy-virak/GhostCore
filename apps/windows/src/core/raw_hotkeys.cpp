#include "core/raw_hotkeys.hpp"
#include "ghostcore_ai/screen_agent.hpp"

#include <utility>
#include <vector>

namespace ghostcore::win32 {

namespace {

constexpr wchar_t kRawInputClassName[] = L"GhostCoreRawInputSinkClass";
constexpr USHORT kHidUsagePageGeneric = 0x01;
constexpr USHORT kHidUsageGenericKeyboard = 0x06;

}  // namespace

RawHotkeys::~RawHotkeys() {
    stop();
}

bool RawHotkeys::start(HINSTANCE instance, HotkeyCallbacks callbacks) {
    stop();
    callbacks_ = std::move(callbacks);
    keyDownState_.fill(false);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &RawHotkeys::staticWndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kRawInputClassName;

    if (RegisterClassExW(&wc) == 0) {
        return false;
    }
    windowClass_ = ScopedWindowClass(instance, kRawInputClassName);

    HWND created = CreateWindowExW(
        0,
        kRawInputClassName,
        L"GhostCoreRawInputSink",
        0,
        0,
        0,
        0,
        0,
        HWND_MESSAGE,
        nullptr,
        instance,
        this);

    if (created == nullptr) {
        windowClass_.reset();
        return false;
    }
    messageHwnd_.reset(created);

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = kHidUsagePageGeneric;
    rid.usUsage = kHidUsageGenericKeyboard;
    rid.dwFlags = RIDEV_INPUTSINK;
    rid.hwndTarget = messageHwnd_.get();

    if (RegisterRawInputDevices(&rid, 1, sizeof(RAWINPUTDEVICE)) == FALSE) {
        stop();
        return false;
    }

    registered_ = true;
    return true;
}

void RawHotkeys::stop() noexcept {
    if (registered_) {
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = kHidUsagePageGeneric;
        rid.usUsage = kHidUsageGenericKeyboard;
        rid.dwFlags = RIDEV_REMOVE;
        rid.hwndTarget = nullptr;
        RegisterRawInputDevices(&rid, 1, sizeof(RAWINPUTDEVICE));
        registered_ = false;
    }

    messageHwnd_.reset();
    windowClass_.reset();
    keyDownState_.fill(false);
}

LRESULT CALLBACK RawHotkeys::staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    RawHotkeys* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<RawHotkeys*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<RawHotkeys*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->handleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT RawHotkeys::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_INPUT) {
        handleRawInput(reinterpret_cast<HRAWINPUT>(lParam));
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RawHotkeys::handleRawInput(HRAWINPUT rawInputHandle) {
    UINT dataSize = 0;
    if (GetRawInputData(
            rawInputHandle,
            RID_INPUT,
            nullptr,
            &dataSize,
            sizeof(RAWINPUTHEADER)) != 0 ||
        dataSize == 0) {
        return;
    }

    std::vector<BYTE> buffer(dataSize);
    if (GetRawInputData(
            rawInputHandle,
            RID_INPUT,
            buffer.data(),
            &dataSize,
            sizeof(RAWINPUTHEADER)) != dataSize) {
        return;
    }

    const auto* raw = reinterpret_cast<const RAWINPUT*>(buffer.data());
    if (raw->header.dwType != RIM_TYPEKEYBOARD) {
        return;
    }

    const RAWKEYBOARD& kb = raw->data.keyboard;
    const USHORT vk = kb.VKey;
    if (vk >= keyDownState_.size()) {
        return;
    }

    const bool isKeyUp = (kb.Flags & RI_KEY_BREAK) != 0;
    if (isKeyUp) {
        keyDownState_[vk] = false;
        return;
    }

    // Ignore auto-repeat while key is held down.
    if (keyDownState_[vk]) {
        return;
    }
    keyDownState_[vk] = true;

    // Esc without modifiers aborts in-flight typing or cancels active region crop.
    if (vk == VK_ESCAPE) {
        if (callbacks_.onEscapePressed) {
            callbacks_.onEscapePressed();
        }
        return;
    }

    const bool ctrlDown =
        keyDownState_[VK_CONTROL] || keyDownState_[VK_LCONTROL] || keyDownState_[VK_RCONTROL] ||
        ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
    const bool shiftDown =
        keyDownState_[VK_SHIFT] || keyDownState_[VK_LSHIFT] || keyDownState_[VK_RSHIFT] ||
        ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
    if (!ctrlDown || !shiftDown) {
        return;
    }

    switch (vk) {
        case 'H':
            if (callbacks_.onToggleCaptureProtection) {
                callbacks_.onToggleCaptureProtection();
            }
            break;

        case 'I':
            if (callbacks_.onToggleClickThrough) {
                callbacks_.onToggleClickThrough();
            }
            break;

        case 'M':
            if (callbacks_.onToggleVisibility) {
                callbacks_.onToggleVisibility();
            }
            break;

        case VK_SPACE:
            if (callbacks_.onToggleQuickType) {
                callbacks_.onToggleQuickType();
            }
            break;

        case 'S':
            if (callbacks_.onCaptureFullScreen) {
                callbacks_.onCaptureFullScreen();
            }
            break;

        case 'A':
            if (callbacks_.onCaptureRegion) {
                callbacks_.onCaptureRegion();
            }
            break;

        case 'V':
            if (callbacks_.onTypeArmedText) {
                callbacks_.onTypeArmedText();
            }
            break;

        case 'X':
            // Unconditional Global Kill Switch: immediately set g_agent_abort before callback.
            ghostcore_ai::trigger_agent_abort();
            if (callbacks_.onAbortTyping) {
                callbacks_.onAbortTyping();
            }
            break;

        case 'Q':
            if (callbacks_.onQuit) {
                callbacks_.onQuit();
            }
            break;

        default:
            break;
    }
}

}  // namespace ghostcore::win32
