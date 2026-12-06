#include "core/desktop_bridge.hpp"

#include <chrono>
#include <utility>
#include <vector>

namespace ghostcore::win32 {

namespace {

struct ScopedDesktop final {
    HDESK handle = nullptr;
    explicit ScopedDesktop(HDESK h) noexcept : handle(h) {}
    ~ScopedDesktop() noexcept {
        if (handle != nullptr) {
            CloseDesktop(handle);
        }
    }
    ScopedDesktop(const ScopedDesktop&) = delete;
    ScopedDesktop& operator=(const ScopedDesktop&) = delete;
};

}  // namespace

bool attachCurrentThreadToInputDesktop() noexcept {
    HDESK rawDesk = OpenInputDesktop(
        0,
        FALSE,
        DESKTOP_READOBJECTS | DESKTOP_CREATEWINDOW | DESKTOP_WRITEOBJECTS | DESKTOP_SWITCHDESKTOP);
    if (rawDesk == nullptr) {
        rawDesk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS | DESKTOP_CREATEWINDOW);
    }
    if (rawDesk == nullptr) {
        return false;
    }

    const ScopedDesktop desk(rawDesk);
    return SetThreadDesktop(desk.handle) != FALSE;
}

std::optional<std::wstring> queryActiveInputDesktopName() {
    HDESK rawDesk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (rawDesk == nullptr) {
        return std::nullopt;
    }
    const ScopedDesktop desk(rawDesk);

    DWORD neededBytes = 0;
    GetUserObjectInformationW(desk.handle, UOI_NAME, nullptr, 0, &neededBytes);
    if (neededBytes == 0) {
        return std::nullopt;
    }

    std::vector<wchar_t> buffer((neededBytes / sizeof(wchar_t)) + 1, L'\0');
    if (GetUserObjectInformationW(
            desk.handle,
            UOI_NAME,
            buffer.data(),
            static_cast<DWORD>(buffer.size() * sizeof(wchar_t)),
            &neededBytes) == FALSE) {
        return std::nullopt;
    }

    return std::wstring(buffer.data());
}

DesktopWatchdog::~DesktopWatchdog() {
    stop();
}

void DesktopWatchdog::start(bool initiallyEnabled, DesktopSwitchCallback onSwitch) {
    stop();
    onSwitch_ = std::move(onSwitch);
    enabled_.store(initiallyEnabled, std::memory_order_relaxed);

    thread_ = std::jthread([this](std::stop_token stopToken) {
        std::wstring lastDesktopName = queryActiveInputDesktopName().value_or(L"Default");

        while (!stopToken.stop_requested()) {
            // Sleep 500ms in small slices so shutdown is responsive.
            for (int i = 0; i < 10 && !stopToken.stop_requested(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            if (stopToken.stop_requested()) {
                break;
            }
            if (!enabled_.load(std::memory_order_relaxed)) {
                continue;
            }

            if (const auto current = queryActiveInputDesktopName(); current.has_value()) {
                if (!current->empty() && *current != lastDesktopName) {
                    lastDesktopName = *current;
                    if (onSwitch_) {
                        onSwitch_(lastDesktopName);
                    }
                }
            }
        }
    });
}

void DesktopWatchdog::stop() noexcept {
    if (thread_.joinable()) {
        thread_.request_stop();
        thread_.join();
    }
}

}  // namespace ghostcore::win32
