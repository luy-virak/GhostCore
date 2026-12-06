#pragma once

#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ghostcore::win32 {

struct CapturedImage {
    bool ok = false;
    int width = 0;
    int height = 0;
    RECT monitorRect{};
    RECT virtualDesktopRect{};
    std::vector<std::uint8_t> jpegBytes;
    std::string base64Jpeg;
    bool usedGdiFallback = false;
    std::string error;
};

class DxgiScreenCapturer final {
public:
    DxgiScreenCapturer() = default;
    ~DxgiScreenCapturer() = default;

    DxgiScreenCapturer(const DxgiScreenCapturer&) = delete;
    DxgiScreenCapturer& operator=(const DxgiScreenCapturer&) = delete;

    // Captures the active monitor (or the specified virtual-screen crop rectangle),
    // resizes to at most `maxWidth` pixels wide, encodes JPEG in memory via stb_image_write,
    // and base64-encodes in RAM with zero temp files written to disk.
    [[nodiscard]] CapturedImage capture(
        std::optional<RECT> cropRect = std::nullopt,
        int maxWidth = 1280,
        int jpegQuality = 82);

private:
    struct RawRgbFrame {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> rgb;
    };

    [[nodiscard]] bool captureViaDxgi(
        HMONITOR targetMonitor,
        const RECT& captureRect,
        RawRgbFrame& outFrame);

    [[nodiscard]] bool captureViaGdi(const RECT& captureRect, RawRgbFrame& outFrame);

    static void resizeRgbIfNeeded(RawRgbFrame& frame, int maxWidth);
};

}  // namespace ghostcore::win32
