#pragma once

#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <cstdint>

namespace ghostcore::win32 {

class Dx11Renderer final {
public:
    Dx11Renderer() = default;
    ~Dx11Renderer();

    Dx11Renderer(const Dx11Renderer&) = delete;
    Dx11Renderer& operator=(const Dx11Renderer&) = delete;

    [[nodiscard]] bool initialize(HWND hwnd, std::uint32_t width, std::uint32_t height);
    void shutdown() noexcept;

    void resize(std::uint32_t width, std::uint32_t height);
    void beginFrame();
    void endFrame();

    [[nodiscard]] bool isInitialized() const noexcept { return initialized_; }

private:
    [[nodiscard]] bool createRenderTarget();
    void releaseRenderTarget() noexcept;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTargetView_;

    bool imguiDx11Initialized_ = false;
    bool imguiWin32Initialized_ = false;
    bool imguiContextCreated_ = false;
    bool initialized_ = false;
};

}  // namespace ghostcore::win32
