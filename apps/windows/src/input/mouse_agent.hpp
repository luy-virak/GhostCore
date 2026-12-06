#pragma once

#include "ghostcore_ai/screen_agent.hpp"
#include "input/armed_typer.hpp"

#include <string>

namespace ghostcore::win32 {

// DPI-safe mouse & action executor using Win32 SendInput with
// MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
// smooth ~120ms glide interpolation, and instant Global Kill Switch checks.
class MouseAgent final {
public:
    MouseAgent() = default;
    ~MouseAgent() = default;

    // Smoothly glides the cursor (~120ms) to (absX, absY) in [0..65535] virtual-desktop space.
    // Returns false if aborted via g_agent_abort.
    [[nodiscard]] bool glideTo(int absX, int absY, int durationMs = 120) const;

    // Glides to target and sends left-button down + up.
    [[nodiscard]] bool clickAt(int absX, int absY) const;

    // Glides + clicks target to focus input, then types text via ArmedTyper.
    [[nodiscard]] bool typeAt(
        int absX,
        int absY,
        const std::string& utf8Text,
        ArmedTyper& typer,
        int cadenceMs) const;

    // Glides to target and sends MOUSEEVENTF_WHEEL (positive = up, negative = down).
    [[nodiscard]] bool scrollAt(int absX, int absY, int wheelDelta = -360) const;
};

}  // namespace ghostcore::win32
