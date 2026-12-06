#include "capture/dxgi_capture.hpp"

#include "core/win32_raii.hpp"
#include "ghostcore_ai/encoding.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ghostcore::win32 {

namespace {

void stbWriteToVector(void* context, void* data, int size) {
    if (context == nullptr || data == nullptr || size <= 0) {
        return;
    }
    auto* out = static_cast<std::vector<std::uint8_t>*>(context);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

RECT resolveMonitorRect(HMONITOR monitor) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(MONITORINFO);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &mi) != FALSE) {
        return mi.rcMonitor;
    }
    return RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}

RECT clampRectToBounds(const RECT& r, const RECT& bounds) {
    RECT out{};
    out.left = std::clamp(std::min(r.left, r.right), bounds.left, bounds.right);
    out.right = std::clamp(std::max(r.left, r.right), bounds.left, bounds.right);
    out.top = std::clamp(std::min(r.top, r.bottom), bounds.top, bounds.bottom);
    out.bottom = std::clamp(std::max(r.top, r.bottom), bounds.top, bounds.bottom);
    return out;
}

}  // namespace

CapturedImage DxgiScreenCapturer::capture(
    std::optional<RECT> cropRect,
    int maxWidth,
    int jpegQuality) {
    CapturedImage result{};

    POINT referencePoint{};
    if (cropRect.has_value()) {
        referencePoint.x = (cropRect->left + cropRect->right) / 2;
        referencePoint.y = (cropRect->top + cropRect->bottom) / 2;
    } else {
        GetCursorPos(&referencePoint);
    }

    HMONITOR monitor = MonitorFromPoint(referencePoint, MONITOR_DEFAULTTONEAREST);
    const RECT monitorRect = resolveMonitorRect(monitor);

    result.monitorRect = monitorRect;
    result.virtualDesktopRect.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    result.virtualDesktopRect.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    result.virtualDesktopRect.right =
        result.virtualDesktopRect.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    result.virtualDesktopRect.bottom =
        result.virtualDesktopRect.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);

    RECT captureRect = monitorRect;
    if (cropRect.has_value()) {
        captureRect = clampRectToBounds(*cropRect, monitorRect);
    }

    const int targetW = captureRect.right - captureRect.left;
    const int targetH = captureRect.bottom - captureRect.top;
    if (targetW <= 0 || targetH <= 0) {
        result.error = "Invalid capture region dimensions.";
        return result;
    }

    RawRgbFrame frame{};
    bool captured = captureViaDxgi(monitor, captureRect, frame);
    if (!captured) {
        result.usedGdiFallback = true;
        captured = captureViaGdi(captureRect, frame);
    }

    if (!captured || frame.rgb.empty() || frame.width <= 0 || frame.height <= 0) {
        result.error = "Failed to capture screen via DXGI Desktop Duplication and GDI fallback.";
        return result;
    }

    resizeRgbIfNeeded(frame, maxWidth);

    result.jpegBytes.reserve(static_cast<std::size_t>(frame.width * frame.height / 4));
    const int encoded = stbi_write_jpg_to_func(
        &stbWriteToVector,
        &result.jpegBytes,
        frame.width,
        frame.height,
        3,
        frame.rgb.data(),
        std::clamp(jpegQuality, 30, 95));

    if (encoded == 0 || result.jpegBytes.empty()) {
        result.error = "Failed to encode captured frame to JPEG in memory.";
        return result;
    }

    result.width = frame.width;
    result.height = frame.height;
    result.base64Jpeg = ghostcore_ai::base64_encode(result.jpegBytes);
    result.ok = !result.base64Jpeg.empty();
    return result;
}

bool DxgiScreenCapturer::captureViaDxgi(
    HMONITOR targetMonitor,
    const RECT& captureRect,
    RawRgbFrame& outFrame) {
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter1> matchedAdapter;
    Microsoft::WRL::ComPtr<IDXGIOutput> matchedOutput;
    DXGI_OUTPUT_DESC outputDesc{};

    for (UINT a = 0;; ++a) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        for (UINT o = 0;; ++o) {
            Microsoft::WRL::ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(o, output.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) {
                break;
            }
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == targetMonitor) {
                matchedAdapter = adapter;
                matchedOutput = output;
                outputDesc = desc;
                break;
            }
        }
        if (matchedOutput) {
            break;
        }
    }

    if (!matchedAdapter || !matchedOutput) {
        return false;
    }

    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL featureLevel{};
    constexpr D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0,
    };

    if (FAILED(D3D11CreateDevice(
            matchedAdapter.Get(),
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            0,
            kLevels,
            2,
            D3D11_SDK_VERSION,
            device.GetAddressOf(),
            &featureLevel,
            context.GetAddressOf()))) {
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIOutput1> output1;
    if (FAILED(matchedOutput.As(&output1))) {
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication;
    if (FAILED(output1->DuplicateOutput(device.Get(), duplication.GetAddressOf()))) {
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIResource> desktopResource;
    DXGI_OUTDUPL_FRAME_INFO frameInfo{};
    HRESULT hr = E_FAIL;

    // Desktop Duplication may return DXGI_ERROR_WAIT_TIMEOUT on the very first call
    // before a desktop update occurs; retry briefly before falling back to GDI.
    for (int attempt = 0; attempt < 3; ++attempt) {
        hr = duplication->AcquireNextFrame(120, &frameInfo, desktopResource.GetAddressOf());
        if (SUCCEEDED(hr)) {
            if (frameInfo.LastPresentTime.QuadPart != 0 || attempt == 2) {
                break;
            }
            desktopResource.Reset();
            duplication->ReleaseFrame();
        } else if (hr != DXGI_ERROR_WAIT_TIMEOUT) {
            return false;
        }
    }

    if (FAILED(hr) || !desktopResource) {
        return false;
    }

    struct ReleaseFrameGuard {
        IDXGIOutputDuplication* dupl = nullptr;
        ~ReleaseFrameGuard() noexcept {
            if (dupl != nullptr) {
                dupl->ReleaseFrame();
            }
        }
    } frameGuard{duplication.Get()};

    Microsoft::WRL::ComPtr<ID3D11Texture2D> acquiredTex;
    if (FAILED(desktopResource.As(&acquiredTex))) {
        return false;
    }

    D3D11_TEXTURE2D_DESC texDesc{};
    acquiredTex->GetDesc(&texDesc);

    D3D11_TEXTURE2D_DESC stagingDesc = texDesc;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> stagingTex;
    if (FAILED(device->CreateTexture2D(&stagingDesc, nullptr, stagingTex.GetAddressOf()))) {
        return false;
    }

    context->CopyResource(stagingTex.Get(), acquiredTex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(stagingTex.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return false;
    }

    const int monLeft = outputDesc.DesktopCoordinates.left;
    const int monTop = outputDesc.DesktopCoordinates.top;
    const int cropX = std::clamp(
        static_cast<int>(captureRect.left - monLeft),
        0,
        static_cast<int>(texDesc.Width));
    const int cropY = std::clamp(
        static_cast<int>(captureRect.top - monTop),
        0,
        static_cast<int>(texDesc.Height));
    const int cropW = std::clamp(
        static_cast<int>(captureRect.right - captureRect.left),
        0,
        static_cast<int>(texDesc.Width) - cropX);
    const int cropH = std::clamp(
        static_cast<int>(captureRect.bottom - captureRect.top),
        0,
        static_cast<int>(texDesc.Height) - cropY);

    if (cropW <= 0 || cropH <= 0) {
        context->Unmap(stagingTex.Get(), 0);
        return false;
    }

    outFrame.width = cropW;
    outFrame.height = cropH;
    outFrame.rgb.resize(static_cast<std::size_t>(cropW) * static_cast<std::size_t>(cropH) * 3u);

    const auto* srcBase = static_cast<const std::uint8_t*>(mapped.pData);
    for (int y = 0; y < cropH; ++y) {
        const std::uint8_t* srcRow =
            srcBase + static_cast<std::size_t>(cropY + y) * mapped.RowPitch +
            static_cast<std::size_t>(cropX) * 4u;
        std::uint8_t* dstRow =
            outFrame.rgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(cropW) * 3u;

        for (int x = 0; x < cropW; ++x) {
            // DXGI desktop surface is BGRA8
            dstRow[x * 3 + 0] = srcRow[x * 4 + 2];
            dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
            dstRow[x * 3 + 2] = srcRow[x * 4 + 0];
        }
    }

    context->Unmap(stagingTex.Get(), 0);
    return true;
}

bool DxgiScreenCapturer::captureViaGdi(const RECT& captureRect, RawRgbFrame& outFrame) {
    const int width = captureRect.right - captureRect.left;
    const int height = captureRect.bottom - captureRect.top;
    if (width <= 0 || height <= 0) {
        return false;
    }

    HDC screenDc = GetDC(nullptr);
    if (screenDc == nullptr) {
        return false;
    }

    struct ScreenDcGuard {
        HDC dc = nullptr;
        ~ScreenDcGuard() noexcept {
            if (dc != nullptr) {
                ReleaseDC(nullptr, dc);
            }
        }
    } screenDcGuard{screenDc};

    HDC memDc = CreateCompatibleDC(screenDc);
    if (memDc == nullptr) {
        return false;
    }

    struct MemDcGuard {
        HDC dc = nullptr;
        ~MemDcGuard() noexcept {
            if (dc != nullptr) {
                DeleteDC(dc);
            }
        }
    } memDcGuard{memDc};

    ScopedGdiObject<HBITMAP> bitmap(CreateCompatibleBitmap(screenDc, width, height));
    if (!bitmap) {
        return false;
    }

    HGDIOBJ oldObj = SelectObject(memDc, bitmap.get());
    const BOOL bltOk = BitBlt(
        memDc,
        0,
        0,
        width,
        height,
        screenDc,
        captureRect.left,
        captureRect.top,
        SRCCOPY);
    SelectObject(memDc, oldObj);

    if (bltOk == FALSE) {
        return false;
    }

    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = width;
    bi.biHeight = -height;  // top-down
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;

    std::vector<std::uint8_t> bgra(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);

    if (GetDIBits(
            screenDc,
            bitmap.get(),
            0,
            static_cast<UINT>(height),
            bgra.data(),
            reinterpret_cast<BITMAPINFO*>(&bi),
            DIB_RGB_COLORS) == 0) {
        return false;
    }

    outFrame.width = width;
    outFrame.height = height;
    outFrame.rgb.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u);

    const std::size_t pixelCount =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (std::size_t i = 0; i < pixelCount; ++i) {
        outFrame.rgb[i * 3 + 0] = bgra[i * 4 + 2];
        outFrame.rgb[i * 3 + 1] = bgra[i * 4 + 1];
        outFrame.rgb[i * 3 + 2] = bgra[i * 4 + 0];
    }

    return true;
}

void DxgiScreenCapturer::resizeRgbIfNeeded(RawRgbFrame& frame, int maxWidth) {
    if (maxWidth <= 0 || frame.width <= maxWidth || frame.height <= 0) {
        return;
    }

    const int dstW = maxWidth;
    const int dstH = std::max(
        1,
        static_cast<int>(std::lround(
            static_cast<double>(frame.height) * static_cast<double>(dstW) /
            static_cast<double>(frame.width))));

    std::vector<std::uint8_t> resized(
        static_cast<std::size_t>(dstW) * static_cast<std::size_t>(dstH) * 3u);

    const float scaleX = static_cast<float>(frame.width) / static_cast<float>(dstW);
    const float scaleY = static_cast<float>(frame.height) / static_cast<float>(dstH);

    for (int y = 0; y < dstH; ++y) {
        const float srcYf = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
        const int y0 = std::clamp(static_cast<int>(std::floor(srcYf)), 0, frame.height - 1);
        const int y1 = std::clamp(y0 + 1, 0, frame.height - 1);
        const float fy = std::clamp(srcYf - static_cast<float>(y0), 0.0f, 1.0f);

        for (int x = 0; x < dstW; ++x) {
            const float srcXf = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
            const int x0 = std::clamp(static_cast<int>(std::floor(srcXf)), 0, frame.width - 1);
            const int x1 = std::clamp(x0 + 1, 0, frame.width - 1);
            const float fx = std::clamp(srcXf - static_cast<float>(x0), 0.0f, 1.0f);

            const std::size_t idx00 = (static_cast<std::size_t>(y0) * frame.width + x0) * 3u;
            const std::size_t idx10 = (static_cast<std::size_t>(y0) * frame.width + x1) * 3u;
            const std::size_t idx01 = (static_cast<std::size_t>(y1) * frame.width + x0) * 3u;
            const std::size_t idx11 = (static_cast<std::size_t>(y1) * frame.width + x1) * 3u;
            const std::size_t dstIdx = (static_cast<std::size_t>(y) * dstW + x) * 3u;

            for (int c = 0; c < 3; ++c) {
                const float top =
                    static_cast<float>(frame.rgb[idx00 + c]) * (1.0f - fx) +
                    static_cast<float>(frame.rgb[idx10 + c]) * fx;
                const float bot =
                    static_cast<float>(frame.rgb[idx01 + c]) * (1.0f - fx) +
                    static_cast<float>(frame.rgb[idx11 + c]) * fx;
                const float val = top * (1.0f - fy) + bot * fy;
                resized[dstIdx + c] =
                    static_cast<std::uint8_t>(std::clamp(std::lround(val), 0l, 255l));
            }
        }
    }

    frame.width = dstW;
    frame.height = dstH;
    frame.rgb = std::move(resized);
}

}  // namespace ghostcore::win32
