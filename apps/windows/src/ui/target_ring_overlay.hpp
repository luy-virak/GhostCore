#pragma once

#include "core/win32_raii.hpp"

#include <Windows.h>
#include <d2d1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <string>

namespace ghostcore::win32 {

// Secondary full-screen transparent click-through DX11 + Direct2D overlay
// drawing a glowing cyan targeting crosshair + floating pill ("AI Target · 96%")
// directly over (x, y) while remaining excluded from screen capture.
class TargetRingOverlay final {
public:
    TargetRingOverlay() = default;
    ~TargetRingOverlay();

    TargetRingOverlay(const TargetRingOverlay&) = delete;
    TargetRingOverlay& operator=(const TargetRingOverlay&) = delete;

    [[nodiscard]] bool initialize(HINSTANCE instance);
    void shutdown() noexcept;

    void showTarget(
        int screenX,
        int screenY,
        double confidence,
        const std::string& label,
        bool isRisky);
    void hide() noexcept;

    void renderIfVisible();
    [[nodiscard]] bool isVisible() const noexcept { return visible_; }

private:
    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    [[nodiscard]] bool createDeviceResources();

    ScopedWindowClass windowClass_;
    ScopedHwnd hwnd_;

    int virtualLeft_ = 0;
    int virtualTop_ = 0;
    int virtualWidth_ = 0;
    int virtualHeight_ = 0;

    bool initialized_ = false;
    bool visible_ = false;
    int targetX_ = 0;
    int targetY_ = 0;
    double confidence_ = 0.0;
    std::string label_;
    bool isRisky_ = false;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> d2dTarget_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat_;
};

}  // namespace ghostcore::win32
