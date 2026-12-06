#include "ghostcore/hud_state.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>

namespace ghostcore {

float clampOpacity(float value) noexcept {
    return std::clamp(value, kMinHudOpacity, kMaxHudOpacity);
}

void HudState::setOpacity(float value) noexcept {
    opacity = clampOpacity(value);
}

void HudState::incrementTestClicks() noexcept {
    ++testClickCount;
}

void HudState::submitQuickPrompt(std::string_view text) {
    lastQuickPrompt.assign(text.begin(), text.end());
}

std::string HudState::toJson() const {
    nlohmann::json j{
        {"visible", visible},
        {"captureProtected", captureProtected},
        {"clickThrough", clickThrough},
        {"quickTypeMode", quickTypeMode},
        {"opacity", opacity},
        {"testClickCount", testClickCount},
        {"lastQuickPrompt", lastQuickPrompt},
    };
    return j.dump();
}

HudState HudState::fromJson(std::string_view jsonText) {
    HudState state{};
    const auto j = nlohmann::json::parse(jsonText, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        return state;
    }
    if (j.contains("visible") && j["visible"].is_boolean()) {
        state.visible = j["visible"].get<bool>();
    }
    if (j.contains("captureProtected") && j["captureProtected"].is_boolean()) {
        state.captureProtected = j["captureProtected"].get<bool>();
    }
    if (j.contains("clickThrough") && j["clickThrough"].is_boolean()) {
        state.clickThrough = j["clickThrough"].get<bool>();
    }
    if (j.contains("quickTypeMode") && j["quickTypeMode"].is_boolean()) {
        state.quickTypeMode = j["quickTypeMode"].get<bool>();
    }
    if (j.contains("opacity") && j["opacity"].is_number()) {
        state.setOpacity(j["opacity"].get<float>());
    }
    if (j.contains("testClickCount") && j["testClickCount"].is_number_unsigned()) {
        state.testClickCount = j["testClickCount"].get<std::uint64_t>();
    }
    if (j.contains("lastQuickPrompt") && j["lastQuickPrompt"].is_string()) {
        state.lastQuickPrompt = j["lastQuickPrompt"].get<std::string>();
    }
    return state;
}

}  // namespace ghostcore
