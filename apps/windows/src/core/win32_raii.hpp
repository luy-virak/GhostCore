#pragma once

#include <Windows.h>
#include <objbase.h>

#include <string>
#include <utility>

namespace ghostcore::win32 {

class ScopedCom final {
public:
    explicit ScopedCom(DWORD coInit = COINIT_APARTMENTTHREADED) noexcept
        : hr_(CoInitializeEx(nullptr, coInit)) {}

    ~ScopedCom() noexcept {
        if (SUCCEEDED(hr_)) {
            CoUninitialize();
        }
    }

    ScopedCom(const ScopedCom&) = delete;
    ScopedCom& operator=(const ScopedCom&) = delete;
    ScopedCom(ScopedCom&&) = delete;
    ScopedCom& operator=(ScopedCom&&) = delete;

    [[nodiscard]] HRESULT result() const noexcept { return hr_; }
    [[nodiscard]] bool ok() const noexcept { return SUCCEEDED(hr_) || hr_ == RPC_E_CHANGED_MODE; }

private:
    HRESULT hr_;
};

class ScopedHwnd final {
public:
    ScopedHwnd() noexcept = default;
    explicit ScopedHwnd(HWND hwnd) noexcept : hwnd_(hwnd) {}

    ~ScopedHwnd() noexcept { reset(); }

    ScopedHwnd(const ScopedHwnd&) = delete;
    ScopedHwnd& operator=(const ScopedHwnd&) = delete;

    ScopedHwnd(ScopedHwnd&& other) noexcept : hwnd_(std::exchange(other.hwnd_, nullptr)) {}
    ScopedHwnd& operator=(ScopedHwnd&& other) noexcept {
        if (this != &other) {
            reset();
            hwnd_ = std::exchange(other.hwnd_, nullptr);
        }
        return *this;
    }

    void reset(HWND hwnd = nullptr) noexcept {
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            DestroyWindow(hwnd_);
        }
        hwnd_ = hwnd;
    }

    [[nodiscard]] HWND get() const noexcept { return hwnd_; }
    [[nodiscard]] explicit operator bool() const noexcept { return hwnd_ != nullptr; }

private:
    HWND hwnd_ = nullptr;
};

class ScopedWindowClass final {
public:
    ScopedWindowClass() noexcept = default;
    ScopedWindowClass(HINSTANCE instance, std::wstring className) noexcept
        : instance_(instance), className_(std::move(className)) {}

    ~ScopedWindowClass() noexcept { reset(); }

    ScopedWindowClass(const ScopedWindowClass&) = delete;
    ScopedWindowClass& operator=(const ScopedWindowClass&) = delete;

    ScopedWindowClass(ScopedWindowClass&& other) noexcept
        : instance_(std::exchange(other.instance_, nullptr)),
          className_(std::move(other.className_)) {}

    ScopedWindowClass& operator=(ScopedWindowClass&& other) noexcept {
        if (this != &other) {
            reset();
            instance_ = std::exchange(other.instance_, nullptr);
            className_ = std::move(other.className_);
        }
        return *this;
    }

    void reset() noexcept {
        if (instance_ != nullptr && !className_.empty()) {
            UnregisterClassW(className_.c_str(), instance_);
            instance_ = nullptr;
            className_.clear();
        }
    }

private:
    HINSTANCE instance_ = nullptr;
    std::wstring className_;
};

class ScopedIcon final {
public:
    ScopedIcon() noexcept = default;
    explicit ScopedIcon(HICON icon) noexcept : icon_(icon) {}
    ~ScopedIcon() noexcept { reset(); }

    ScopedIcon(const ScopedIcon&) = delete;
    ScopedIcon& operator=(const ScopedIcon&) = delete;

    ScopedIcon(ScopedIcon&& other) noexcept : icon_(std::exchange(other.icon_, nullptr)) {}
    ScopedIcon& operator=(ScopedIcon&& other) noexcept {
        if (this != &other) {
            reset();
            icon_ = std::exchange(other.icon_, nullptr);
        }
        return *this;
    }

    void reset(HICON icon = nullptr) noexcept {
        if (icon_ != nullptr) {
            DestroyIcon(icon_);
        }
        icon_ = icon;
    }

    [[nodiscard]] HICON get() const noexcept { return icon_; }
    [[nodiscard]] explicit operator bool() const noexcept { return icon_ != nullptr; }

private:
    HICON icon_ = nullptr;
};

class ScopedMenu final {
public:
    ScopedMenu() noexcept = default;
    explicit ScopedMenu(HMENU menu) noexcept : menu_(menu) {}
    ~ScopedMenu() noexcept { reset(); }

    ScopedMenu(const ScopedMenu&) = delete;
    ScopedMenu& operator=(const ScopedMenu&) = delete;

    ScopedMenu(ScopedMenu&& other) noexcept : menu_(std::exchange(other.menu_, nullptr)) {}
    ScopedMenu& operator=(ScopedMenu&& other) noexcept {
        if (this != &other) {
            reset();
            menu_ = std::exchange(other.menu_, nullptr);
        }
        return *this;
    }

    void reset(HMENU menu = nullptr) noexcept {
        if (menu_ != nullptr) {
            DestroyMenu(menu_);
        }
        menu_ = menu;
    }

    [[nodiscard]] HMENU get() const noexcept { return menu_; }
    [[nodiscard]] explicit operator bool() const noexcept { return menu_ != nullptr; }

private:
    HMENU menu_ = nullptr;
};

template <typename HandleT>
class ScopedGdiObject final {
public:
    ScopedGdiObject() noexcept = default;
    explicit ScopedGdiObject(HandleT handle) noexcept : handle_(handle) {}
    ~ScopedGdiObject() noexcept { reset(); }

    ScopedGdiObject(const ScopedGdiObject&) = delete;
    ScopedGdiObject& operator=(const ScopedGdiObject&) = delete;

    ScopedGdiObject(ScopedGdiObject&& other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)) {}

    ScopedGdiObject& operator=(ScopedGdiObject&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    void reset(HandleT handle = nullptr) noexcept {
        if (handle_ != nullptr) {
            DeleteObject(handle_);
        }
        handle_ = handle;
    }

    [[nodiscard]] HandleT get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

private:
    HandleT handle_ = nullptr;
};

}  // namespace ghostcore::win32
