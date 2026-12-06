#include "ghostcore/hud_state.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("HudState clamps opacity within supported bounds", "[hud_state]") {
    ghostcore::HudState state{};

    state.setOpacity(0.05f);
    REQUIRE(state.opacity == Catch::Approx(ghostcore::kMinHudOpacity));

    state.setOpacity(1.50f);
    REQUIRE(state.opacity == Catch::Approx(ghostcore::kMaxHudOpacity));

    state.setOpacity(0.65f);
    REQUIRE(state.opacity == Catch::Approx(0.65f));
}

TEST_CASE("HudState serializes and deserializes cleanly", "[hud_state]") {
    ghostcore::HudState original{};
    original.visible = false;
    original.captureProtected = false;
    original.clickThrough = true;
    original.quickTypeMode = true;
    original.setOpacity(0.55f);
    original.incrementTestClicks();
    original.incrementTestClicks();
    original.submitQuickPrompt("Explain DX11 swapchains");

    const auto restored = ghostcore::HudState::fromJson(original.toJson());
    REQUIRE(restored.visible == false);
    REQUIRE(restored.captureProtected == false);
    REQUIRE(restored.clickThrough == true);
    REQUIRE(restored.quickTypeMode == true);
    REQUIRE(restored.opacity == Catch::Approx(0.55f));
    REQUIRE(restored.testClickCount == 2);
    REQUIRE(restored.lastQuickPrompt == "Explain DX11 swapchains");
}
