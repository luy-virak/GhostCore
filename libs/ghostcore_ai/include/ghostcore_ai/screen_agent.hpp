#pragma once

#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/sse_router.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ghostcore_ai {

// Global unconditional kill switch shared across planner, typer, and mouse executor.
extern std::atomic<bool> g_agent_abort;

void trigger_agent_abort() noexcept;
void reset_agent_abort() noexcept;
[[nodiscard]] bool is_agent_aborted() noexcept;

struct ScreenRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    [[nodiscard]] int width() const noexcept { return right - left; }
    [[nodiscard]] int height() const noexcept { return bottom - top; }
};

struct VirtualDesktopPoint {
    int pixel_x = 0;
    int pixel_y = 0;
    int abs_x = 0;  // Win32 SendInput MOUSEEVENTF_VIRTUALDESK [0..65535]
    int abs_y = 0;  // Win32 SendInput MOUSEEVENTF_VIRTUALDESK [0..65535]
};

// Maps normalized [0..1000] coordinates on `monitor_rect` to exact Win32
// [0..65535] virtual-desktop coordinates across arbitrary DPI scaling and
// multi-monitor negative-origin layouts.
[[nodiscard]] VirtualDesktopPoint norm_to_virtual_desktop_abs(
    double x_norm,
    double y_norm,
    const ScreenRect& monitor_rect,
    const ScreenRect& virtual_desktop_rect) noexcept;

enum class ScreenActionType {
    Click,
    Type,
    Scroll,
    Done,
    AskUser,
    Invalid,
};

[[nodiscard]] std::string_view action_type_to_string(ScreenActionType type) noexcept;

struct PlannedAction {
    ScreenActionType action = ScreenActionType::Invalid;
    double x_norm = 500.0;
    double y_norm = 500.0;
    std::string text;
    std::string label;
    std::string intent;
    double confidence = 0.0;
    bool is_risky = false;
    std::string provider_used;
    std::string raw_json;
    std::string error_message;

    [[nodiscard]] bool valid() const noexcept {
        return action != ScreenActionType::Invalid && error_message.empty();
    }
};

// Local guardrail: detects high-impact verbs (Submit, Delete, Purchase, Pay, Confirm, Send)
// with word-boundary awareness to avoid false positives (e.g. "Display").
[[nodiscard]] bool contains_risky_keyword(std::string_view text) noexcept;
[[nodiscard]] bool is_action_risky(const PlannedAction& action) noexcept;

class ScreenAgentPlanner final {
public:
    explicit ScreenAgentPlanner(std::shared_ptr<IHttpTransport> transport = nullptr);

    [[nodiscard]] static PlannedAction parse_action_json(std::string_view raw_text);

    [[nodiscard]] PlannedAction plan_next_step(
        const std::vector<ProviderConfig>& providers,
        std::string_view goal,
        std::string_view base64_jpeg,
        int logical_width,
        int logical_height,
        const std::vector<std::string>& step_history,
        const StreamCallbacks& callbacks,
        std::atomic<bool>& cancel_flag) const;

private:
    SseRouter router_;
};

}  // namespace ghostcore_ai
