#pragma once

#include <Windows.h>

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <thread>

namespace ghostcore::win32 {

// Attaches the current thread to the active Win32 input desktop via
// OpenInputDesktop + SetThreadDesktop. MUST be called before creating any HWND
// on the UI thread.
[[nodiscard]] bool attachCurrentThreadToInputDesktop() noexcept;

// Queries the active input desktop name (e.g., L"Default", L"Winlogon") via
// OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS) + GetUserObjectInformationW(UOI_NAME).
[[nodiscard]] std::optional<std::wstring> queryActiveInputDesktopName();

// Background watchdog thread polling the active input desktop every 500ms.
// Controlled by the Settings toggle "Follow Active Input Desktop Watchdog" (default OFF).
class DesktopWatchdog final {
public:
    using DesktopSwitchCallback = std::function<void(const std::wstring& newDesktopName)>;

    DesktopWatchdog() = default;
    ~DesktopWatchdog();

    DesktopWatchdog(const DesktopWatchdog&) = delete;
    DesktopWatchdog& operator=(const DesktopWatchdog&) = delete;

    void start(bool initiallyEnabled, DesktopSwitchCallback onSwitch);
    void stop() noexcept;

    void setEnabled(bool enabled) noexcept {
        enabled_.store(enabled, std::memory_order_relaxed);
    }
    [[nodiscard]] bool isEnabled() const noexcept {
        return enabled_.load(std::memory_order_relaxed);
    }

private:
    std::jthread thread_;
    std::atomic<bool> enabled_{false};
    DesktopSwitchCallback onSwitch_;
};

}  // namespace ghostcore::win32
