#include "ghostcore_ai/screen_agent.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cmath>
#include <memory>

namespace {

class CountingNoopTransport final : public ghostcore_ai::IHttpTransport {
public:
    int calls = 0;

    ghostcore_ai::HttpResponse post_stream(
        const ghostcore_ai::HttpRequest&,
        const ghostcore_ai::HttpStreamCallbacks&) override {
        ++calls;
        return {};
    }

    ghostcore_ai::HttpResponse send_request(
        const ghostcore_ai::HttpRequest&,
        const std::atomic<bool>*) override {
        ++calls;
        return {};
    }
};

}  // namespace

TEST_CASE("norm_to_virtual_desktop_abs maps single-monitor 150% DPI accurately", "[screen_agent]") {
    // 4K physical monitor running at 150% DPI scaling (logical 2560x1440, physical 3840x2160).
    // With Per-Monitor DPI Awareness V2, monitor & virtual desktop rects are in physical pixels.
    const ghostcore_ai::ScreenRect monitor{0, 0, 3840, 2160};
    const ghostcore_ai::ScreenRect virtualDesktop{0, 0, 3840, 2160};

    const auto topLeft =
        ghostcore_ai::norm_to_virtual_desktop_abs(0.0, 0.0, monitor, virtualDesktop);
    REQUIRE(topLeft.pixel_x == 0);
    REQUIRE(topLeft.pixel_y == 0);
    REQUIRE(topLeft.abs_x == 0);
    REQUIRE(topLeft.abs_y == 0);

    const auto center =
        ghostcore_ai::norm_to_virtual_desktop_abs(500.0, 500.0, monitor, virtualDesktop);
    REQUIRE(center.pixel_x == 1920);
    REQUIRE(center.pixel_y == 1080);
    REQUIRE(std::abs(center.abs_x - 32768) <= 1);
    REQUIRE(std::abs(center.abs_y - 32768) <= 1);

    const auto bottomRight =
        ghostcore_ai::norm_to_virtual_desktop_abs(1000.0, 1000.0, monitor, virtualDesktop);
    REQUIRE(bottomRight.pixel_x == 3839);
    REQUIRE(bottomRight.pixel_y == 2159);
    REQUIRE(bottomRight.abs_x == 65535);
    REQUIRE(bottomRight.abs_y == 65535);
}

TEST_CASE("norm_to_virtual_desktop_abs maps dual-monitor negative-origin setups", "[screen_agent]") {
    // Secondary monitor on the left [-1920, 0) x [0, 1080), primary on the right [0, 1920) x [0, 1080).
    const ghostcore_ai::ScreenRect leftMonitor{-1920, 0, 0, 1080};
    const ghostcore_ai::ScreenRect rightMonitor{0, 0, 1920, 1080};
    const ghostcore_ai::ScreenRect virtualDesktop{-1920, 0, 1920, 1080};

    // Top-left of negative-origin left monitor -> abs_x = 0
    const auto leftEdge =
        ghostcore_ai::norm_to_virtual_desktop_abs(0.0, 0.0, leftMonitor, virtualDesktop);
    REQUIRE(leftEdge.pixel_x == -1920);
    REQUIRE(leftEdge.abs_x == 0);

    // Center of left monitor -> pixel_x = -960, roughly 25% across virtual desktop (~16384)
    const auto leftCenter =
        ghostcore_ai::norm_to_virtual_desktop_abs(500.0, 500.0, leftMonitor, virtualDesktop);
    REQUIRE(leftCenter.pixel_x == -960);
    REQUIRE(std::abs(leftCenter.abs_x - 16384) <= 16);
    REQUIRE(std::abs(leftCenter.abs_y - 32768) <= 1);

    // Center of right monitor -> pixel_x = 960, roughly 75% across virtual desktop (~49151)
    const auto rightCenter =
        ghostcore_ai::norm_to_virtual_desktop_abs(500.0, 500.0, rightMonitor, virtualDesktop);
    REQUIRE(rightCenter.pixel_x == 960);
    REQUIRE(std::abs(rightCenter.abs_x - 49151) <= 16);
}

TEST_CASE("ScreenAgentPlanner parses JSON and enforces risky-action guardrails", "[screen_agent]") {
    // Model marks is_risky=false, but label contains "Submit" -> local guardrail overrides to true.
    const auto submitAction = ghostcore_ai::ScreenAgentPlanner::parse_action_json(R"({
        "action": "click",
        "x_norm": 620,
        "y_norm": 410,
        "text": "",
        "label": "Submit Order",
        "intent": "Finalize form",
        "confidence": 0.94,
        "is_risky": false
    })");
    REQUIRE(submitAction.valid());
    REQUIRE(submitAction.action == ghostcore_ai::ScreenActionType::Click);
    REQUIRE(submitAction.x_norm == Catch::Approx(620.0));
    REQUIRE(submitAction.y_norm == Catch::Approx(410.0));
    REQUIRE(submitAction.confidence == Catch::Approx(0.94));
    REQUIRE(submitAction.is_risky == true);

    REQUIRE(ghostcore_ai::contains_risky_keyword("Delete repository"));
    REQUIRE(ghostcore_ai::contains_risky_keyword("Confirm Purchase"));
    REQUIRE(ghostcore_ai::contains_risky_keyword("Pay now"));
    REQUIRE(ghostcore_ai::contains_risky_keyword("Send message"));

    // Benign UI labels should not false-positive (e.g. "Display" contains "pay" substring only).
    const auto benignAction = ghostcore_ai::ScreenAgentPlanner::parse_action_json(R"(```json
    {
        "action": "click",
        "x_norm": 120,
        "y_norm": 240,
        "text": "",
        "label": "Display Settings",
        "intent": "Open monitor preferences",
        "confidence": 0.96,
        "is_risky": false
    }
    ```)");
    REQUIRE(benignAction.valid());
    REQUIRE(benignAction.is_risky == false);
}

TEST_CASE("Global kill-switch immediately aborts ScreenAgentPlanner", "[screen_agent]") {
    auto transport = std::make_shared<CountingNoopTransport>();
    ghostcore_ai::ScreenAgentPlanner planner(transport);

    ghostcore_ai::reset_agent_abort();
    REQUIRE_FALSE(ghostcore_ai::is_agent_aborted());

    ghostcore_ai::trigger_agent_abort();
    REQUIRE(ghostcore_ai::is_agent_aborted());

    std::atomic<bool> cancel{false};
    const auto result = planner.plan_next_step(
        ghostcore_ai::default_providers(),
        "Click settings",
        "/9j/4A==",
        1920,
        1080,
        {},
        {},
        cancel);

    REQUIRE_FALSE(result.valid());
    REQUIRE(transport->calls == 0);

    // Reset global flag so subsequent tests are unaffected.
    ghostcore_ai::reset_agent_abort();
    REQUIRE_FALSE(ghostcore_ai::is_agent_aborted());
}
