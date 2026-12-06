#include "ui/target_ring_overlay.hpp"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ghostcore::win32 {

namespace {

constexpr wchar_t kTargetRingClassName[] = L"GhostCoreTargetRingOverlayClass";

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int len = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

}  // namespace

TargetRingOverlay::~TargetRingOverlay() {
    shutdown();
}

bool TargetRingOverlay::initialize(HINSTANCE instance) {
    shutdown();

    virtualLeft_ = GetSystemMetrics(SM_XVIRTUALSCREEN);
    virtualTop_ = GetSystemMetrics(SM_YVIRTUALSCREEN);
    virtualWidth_ = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    virtualHeight_ = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &TargetRingOverlay::staticWndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kTargetRingClassName;

    if (RegisterClassExW(&wc) == 0) {
        return false;
    }
    windowClass_ = ScopedWindowClass(instance, kTargetRingClassName);

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT |
                          WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    HWND created = CreateWindowExW(
        exStyle,
        kTargetRingClassName,
        L"GhostCore Target Ring",
        WS_POPUP,
        virtualLeft_,
        virtualTop_,
        virtualWidth_,
        virtualHeight_,
        nullptr,
        nullptr,
        instance,
        nullptr);

    if (created == nullptr) {
        shutdown();
        return false;
    }
    hwnd_.reset(created);

    SetLayeredWindowAttributes(hwnd_.get(), 0, 255, LWA_ALPHA);
    const MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd_.get(), &margins);
    SetWindowDisplayAffinity(hwnd_.get(), WDA_EXCLUDEFROMCAPTURE);

    if (!createDeviceResources()) {
        shutdown();
        return false;
    }

    initialized_ = true;
    visible_ = false;
    return true;
}

void TargetRingOverlay::shutdown() noexcept {
    hide();
    textFormat_.Reset();
    dwriteFactory_.Reset();
    d2dTarget_.Reset();
    d2dFactory_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    hwnd_.reset();
    windowClass_.reset();
    initialized_ = false;
}

bool TargetRingOverlay::createDeviceResources() {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = static_cast<UINT>(virtualWidth_);
    sd.BufferDesc.Height = static_cast<UINT>(virtualHeight_);
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_.get();
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    constexpr D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0,
    };
    D3D_FEATURE_LEVEL level{};

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        kLevels,
        2,
        D3D11_SDK_VERSION,
        &sd,
        swapChain_.GetAddressOf(),
        device_.GetAddressOf(),
        &level,
        context_.GetAddressOf());

    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            kLevels,
            2,
            D3D11_SDK_VERSION,
            &sd,
            swapChain_.GetAddressOf(),
            device_.GetAddressOf(),
            &level,
            context_.GetAddressOf());
    }
    if (FAILED(hr)) {
        return false;
    }

    if (FAILED(D2D1CreateFactory(
            D2D1_FACTORY_TYPE_SINGLE_THREADED,
            d2dFactory_.GetAddressOf()))) {
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGISurface> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) {
        return false;
    }

    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);

    if (FAILED(d2dFactory_->CreateDxgiSurfaceRenderTarget(
            backBuffer.Get(),
            &props,
            d2dTarget_.GetAddressOf()))) {
        return false;
    }

    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
        return false;
    }

    if (FAILED(dwriteFactory_->CreateTextFormat(
            L"Segoe UI",
            nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            13.0f,
            L"en-us",
            textFormat_.GetAddressOf()))) {
        return false;
    }

    textFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    textFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return true;
}

void TargetRingOverlay::showTarget(
    int screenX,
    int screenY,
    double confidence,
    const std::string& label,
    bool isRisky) {
    if (!initialized_ || !hwnd_) {
        return;
    }

    targetX_ = screenX;
    targetY_ = screenY;
    confidence_ = std::clamp(confidence, 0.0, 1.0);
    label_ = label;
    isRisky_ = isRisky;

    if (!visible_) {
        visible_ = true;
        ShowWindow(hwnd_.get(), SW_SHOWNOACTIVATE);
        SetWindowPos(
            hwnd_.get(),
            HWND_TOPMOST,
            virtualLeft_,
            virtualTop_,
            virtualWidth_,
            virtualHeight_,
            SWP_NOACTIVATE);
    }
    renderIfVisible();
}

void TargetRingOverlay::hide() noexcept {
    if (visible_ && hwnd_) {
        ShowWindow(hwnd_.get(), SW_HIDE);
    }
    visible_ = false;
}

void TargetRingOverlay::renderIfVisible() {
    if (!initialized_ || !visible_ || !d2dTarget_ || !swapChain_) {
        return;
    }

    const float cx = static_cast<float>(targetX_ - virtualLeft_);
    const float cy = static_cast<float>(targetY_ - virtualTop_);

    const D2D1_COLOR_F accent = isRisky_
        ? D2D1::ColorF(0.98f, 0.65f, 0.14f, 0.96f)   // Amber for risky targets
        : D2D1::ColorF(0.24f, 0.92f, 0.84f, 0.96f);  // Glowing cyan for normal targets
    const D2D1_COLOR_F glow = isRisky_
        ? D2D1::ColorF(0.98f, 0.65f, 0.14f, 0.28f)
        : D2D1::ColorF(0.24f, 0.92f, 0.84f, 0.28f);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> accentBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> glowBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> pillBgBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush;

    d2dTarget_->CreateSolidColorBrush(accent, accentBrush.GetAddressOf());
    d2dTarget_->CreateSolidColorBrush(glow, glowBrush.GetAddressOf());
    d2dTarget_->CreateSolidColorBrush(
        D2D1::ColorF(20.0f / 255.0f, 22.0f / 255.0f, 27.0f / 255.0f, 0.92f),
        pillBgBrush.GetAddressOf());
    d2dTarget_->CreateSolidColorBrush(
        D2D1::ColorF(0.95f, 0.97f, 1.0f, 0.98f),
        textBrush.GetAddressOf());

    d2dTarget_->BeginDraw();
    d2dTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    if (accentBrush && glowBrush && pillBgBrush && textBrush) {
        // Outer glow halo + crisp inner targeting ring
        d2dTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 26.0f, 26.0f), glowBrush.Get(), 8.0f);
        d2dTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 20.0f, 20.0f), accentBrush.Get(), 2.2f);
        d2dTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.2f, 3.2f), accentBrush.Get());

        // Crosshair ticks
        d2dTarget_->DrawLine(D2D1::Point2F(cx - 32.0f, cy), D2D1::Point2F(cx - 12.0f, cy), accentBrush.Get(), 1.8f);
        d2dTarget_->DrawLine(D2D1::Point2F(cx + 12.0f, cy), D2D1::Point2F(cx + 32.0f, cy), accentBrush.Get(), 1.8f);
        d2dTarget_->DrawLine(D2D1::Point2F(cx, cy - 32.0f), D2D1::Point2F(cx, cy - 12.0f), accentBrush.Get(), 1.8f);
        d2dTarget_->DrawLine(D2D1::Point2F(cx, cy + 12.0f), D2D1::Point2F(cx, cy + 32.0f), accentBrush.Get(), 1.8f);

        // Floating frosted pill ("AI Target · 96%" or "RISKY · 96%")
        const int pct = static_cast<int>(std::lround(confidence_ * 100.0));
        char pillUtf8[128]{};
        std::snprintf(
            pillUtf8,
            sizeof(pillUtf8),
            "%s \xC2\xB7 %d%%",
            isRisky_ ? "RISKY Target" : "AI Target",
            pct);
        const std::wstring pillWide = utf8ToWide(pillUtf8);

        constexpr float kPillW = 148.0f;
        constexpr float kPillH = 26.0f;
        const float pillX = std::clamp(
            cx - kPillW * 0.5f,
            12.0f,
            static_cast<float>(virtualWidth_) - kPillW - 12.0f);
        const float pillY = (cy > 64.0f) ? (cy - 58.0f) : (cy + 34.0f);

        const D2D1_ROUNDED_RECT pillRect = D2D1::RoundedRect(
            D2D1::RectF(pillX, pillY, pillX + kPillW, pillY + kPillH),
            12.0f,
            12.0f);
        d2dTarget_->FillRoundedRectangle(pillRect, pillBgBrush.Get());
        d2dTarget_->DrawRoundedRectangle(pillRect, accentBrush.Get(), 1.2f);

        d2dTarget_->DrawTextW(
            pillWide.c_str(),
            static_cast<UINT32>(pillWide.size()),
            textFormat_.Get(),
            D2D1::RectF(pillX + 6.0f, pillY, pillX + kPillW - 6.0f, pillY + kPillH),
            textBrush.Get());
    }

    (void)d2dTarget_->EndDraw();
    swapChain_->Present(1, 0);
}

LRESULT CALLBACK TargetRingOverlay::staticWndProc(
    HWND hwnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace ghostcore::win32
