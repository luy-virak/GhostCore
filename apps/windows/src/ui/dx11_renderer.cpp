#include "ui/dx11_renderer.hpp"

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <iterator>

namespace ghostcore::win32 {

Dx11Renderer::~Dx11Renderer() {
    shutdown();
}

bool Dx11Renderer::initialize(HWND hwnd, std::uint32_t width, std::uint32_t height) {
    shutdown();

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = width;
    sd.BufferDesc.Height = height;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
#if defined(_DEBUG)
    createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    D3D_FEATURE_LEVEL featureLevel{};
    constexpr D3D_FEATURE_LEVEL kFeatureLevels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0,
    };

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createDeviceFlags,
        kFeatureLevels,
        static_cast<UINT>(std::size(kFeatureLevels)),
        D3D11_SDK_VERSION,
        &sd,
        swapChain_.GetAddressOf(),
        device_.GetAddressOf(),
        &featureLevel,
        context_.GetAddressOf());

    if (FAILED(hr) && (createDeviceFlags & D3D11_CREATE_DEVICE_DEBUG) != 0) {
        // Retry without the debug layer if Graphics Tools optional feature is not installed.
        createDeviceFlags &= ~D3D11_CREATE_DEVICE_DEBUG;
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            createDeviceFlags,
            kFeatureLevels,
            static_cast<UINT>(std::size(kFeatureLevels)),
            D3D11_SDK_VERSION,
            &sd,
            swapChain_.GetAddressOf(),
            device_.GetAddressOf(),
            &featureLevel,
            context_.GetAddressOf());
    }

    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            createDeviceFlags,
            kFeatureLevels,
            static_cast<UINT>(std::size(kFeatureLevels)),
            D3D11_SDK_VERSION,
            &sd,
            swapChain_.GetAddressOf(),
            device_.GetAddressOf(),
            &featureLevel,
            context_.GetAddressOf());
    }

    if (FAILED(hr)) {
        shutdown();
        return false;
    }

    if (!createRenderTarget()) {
        shutdown();
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    imguiContextCreated_ = true;

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    if (!ImGui_ImplWin32_Init(hwnd)) {
        shutdown();
        return false;
    }
    imguiWin32Initialized_ = true;

    if (!ImGui_ImplDX11_Init(device_.Get(), context_.Get())) {
        shutdown();
        return false;
    }
    imguiDx11Initialized_ = true;

    initialized_ = true;
    return true;
}

void Dx11Renderer::shutdown() noexcept {
    if (imguiDx11Initialized_) {
        ImGui_ImplDX11_Shutdown();
        imguiDx11Initialized_ = false;
    }
    if (imguiWin32Initialized_) {
        ImGui_ImplWin32_Shutdown();
        imguiWin32Initialized_ = false;
    }
    if (imguiContextCreated_) {
        ImGui::DestroyContext();
        imguiContextCreated_ = false;
    }

    releaseRenderTarget();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    initialized_ = false;
}

void Dx11Renderer::resize(std::uint32_t width, std::uint32_t height) {
    if (!initialized_ || !swapChain_ || width == 0 || height == 0) {
        return;
    }

    releaseRenderTarget();
    if (SUCCEEDED(swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0))) {
        (void)createRenderTarget();
    }
}

void Dx11Renderer::beginFrame() {
    if (!initialized_) {
        return;
    }
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void Dx11Renderer::endFrame() {
    if (!initialized_ || !context_ || !swapChain_ || !renderTargetView_) {
        return;
    }

    ImGui::Render();

    // Transparent clear color so DwmExtendFrameIntoClientArea({-1}) renders per-pixel alpha.
    constexpr float kClearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3D11RenderTargetView* rtv = renderTargetView_.Get();
    context_->OMSetRenderTargets(1, &rtv, nullptr);
    context_->ClearRenderTargetView(rtv, kClearColor);

    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swapChain_->Present(1, 0);
}

bool Dx11Renderer::createRenderTarget() {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) {
        return false;
    }

    return SUCCEEDED(device_->CreateRenderTargetView(
        backBuffer.Get(),
        nullptr,
        renderTargetView_.GetAddressOf()));
}

void Dx11Renderer::releaseRenderTarget() noexcept {
    if (context_) {
        context_->OMSetRenderTargets(0, nullptr, nullptr);
    }
    renderTargetView_.Reset();
}

}  // namespace ghostcore::win32
