#include "capture/clipboard_watch.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>
#include <utility>

namespace ghostcore::win32 {

namespace {

constexpr wchar_t kClipboardWatchClassName[] = L"GhostCoreClipboardWatchClass";

bool isWhitespaceOnly(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return std::isspace(c) != 0;
    });
}

}  // namespace

ClipboardWatch::~ClipboardWatch() {
    stop();
}

bool ClipboardWatch::start(HINSTANCE instance, ClipboardTextCallback onClipboardText) {
    stop();
    onClipboardText_ = std::move(onClipboardText);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &ClipboardWatch::staticWndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kClipboardWatchClassName;

    if (RegisterClassExW(&wc) == 0) {
        return false;
    }
    windowClass_ = ScopedWindowClass(instance, kClipboardWatchClassName);

    HWND created = CreateWindowExW(
        0,
        kClipboardWatchClassName,
        L"GhostCoreClipboardWatch",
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

    if (AddClipboardFormatListener(messageHwnd_.get()) == FALSE) {
        stop();
        return false;
    }

    listening_ = true;
    return true;
}

void ClipboardWatch::stop() noexcept {
    if (listening_ && messageHwnd_) {
        RemoveClipboardFormatListener(messageHwnd_.get());
        listening_ = false;
    }
    messageHwnd_.reset();
    windowClass_.reset();
}

void ClipboardWatch::markSelfCopied(std::string_view utf8Text) {
    lastSelfCopied_.assign(utf8Text.begin(), utf8Text.end());
}

LRESULT CALLBACK ClipboardWatch::staticWndProc(
    HWND hwnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam) {
    ClipboardWatch* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<ClipboardWatch*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ClipboardWatch*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->handleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT ClipboardWatch::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_CLIPBOARDUPDATE) {
        if (!enabled_ || !onClipboardText_) {
            return 0;
        }

        auto text = readClipboardUtf8();
        if (!text.has_value() || text->empty() || isWhitespaceOnly(*text)) {
            return 0;
        }

        if (!lastSelfCopied_.empty() && *text == lastSelfCopied_) {
            lastSelfCopied_.clear();
            return 0;
        }

        if (*text == lastDelivered_) {
            return 0;
        }

        lastDelivered_ = *text;
        onClipboardText_(*text);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::optional<std::string> ClipboardWatch::readClipboardUtf8() const {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return std::nullopt;
    }

    // Retry briefly if another process holds the clipboard lock.
    bool opened = false;
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (OpenClipboard(messageHwnd_.get()) != FALSE) {
            opened = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    if (!opened) {
        return std::nullopt;
    }

    struct CloseClipboardGuard {
        ~CloseClipboardGuard() noexcept { CloseClipboard(); }
    } closeGuard;

    HANDLE dataHandle = GetClipboardData(CF_UNICODETEXT);
    if (dataHandle == nullptr) {
        return std::nullopt;
    }

    const auto* wideStr = static_cast<const wchar_t*>(GlobalLock(dataHandle));
    if (wideStr == nullptr) {
        return std::nullopt;
    }

    struct GlobalUnlockGuard {
        HANDLE h = nullptr;
        ~GlobalUnlockGuard() noexcept {
            if (h != nullptr) {
                GlobalUnlock(h);
            }
        }
    } unlockGuard{dataHandle};

    const int wideLen = static_cast<int>(wcslen(wideStr));
    if (wideLen <= 0) {
        return std::string{};
    }

    const int utf8Len = WideCharToMultiByte(
        CP_UTF8,
        0,
        wideStr,
        wideLen,
        nullptr,
        0,
        nullptr,
        nullptr);
    if (utf8Len <= 0) {
        return std::nullopt;
    }

    std::string utf8(static_cast<std::size_t>(utf8Len), '\0');
    WideCharToMultiByte(
        CP_UTF8,
        0,
        wideStr,
        wideLen,
        utf8.data(),
        utf8Len,
        nullptr,
        nullptr);

    return utf8;
}

}  // namespace ghostcore::win32
