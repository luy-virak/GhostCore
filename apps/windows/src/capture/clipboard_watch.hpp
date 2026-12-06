#pragma once

#include "core/win32_raii.hpp"

#include <Windows.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ghostcore::win32 {

class ClipboardWatch final {
public:
    using ClipboardTextCallback = std::function<void(const std::string& utf8Text)>;

    ClipboardWatch() = default;
    ~ClipboardWatch();

    ClipboardWatch(const ClipboardWatch&) = delete;
    ClipboardWatch& operator=(const ClipboardWatch&) = delete;

    [[nodiscard]] bool start(HINSTANCE instance, ClipboardTextCallback onClipboardText);
    void stop() noexcept;

    void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
    [[nodiscard]] bool isEnabled() const noexcept { return enabled_; }

    // Record text copied by GhostCore itself so WM_CLIPBOARDUPDATE ignores it.
    void markSelfCopied(std::string_view utf8Text);

private:
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    [[nodiscard]] std::optional<std::string> readClipboardUtf8() const;

    ScopedWindowClass windowClass_;
    ScopedHwnd messageHwnd_;
    bool listening_ = false;
    bool enabled_ = false;

    std::string lastDelivered_;
    std::string lastSelfCopied_;
    ClipboardTextCallback onClipboardText_;
};

}  // namespace ghostcore::win32
