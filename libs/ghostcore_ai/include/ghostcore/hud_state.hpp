#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ghostcore {

inline constexpr float kMinHudOpacity = 0.30f;
inline constexpr float kMaxHudOpacity = 1.00f;
inline constexpr float kDefaultHudOpacity = 0.88f;

struct HudState {
    bool visible = true;
    bool captureProtected = true;
    bool clickThrough = false;
    bool quickTypeMode = false;
    float opacity = kDefaultHudOpacity;
    std::uint64_t testClickCount = 0;
    std::string lastQuickPrompt;

    void setOpacity(float value) noexcept;
    void incrementTestClicks() noexcept;
    void submitQuickPrompt(std::string_view text);

    [[nodiscard]] std::string toJson() const;
    [[nodiscard]] static HudState fromJson(std::string_view jsonText);
};

[[nodiscard]] float clampOpacity(float value) noexcept;

}  // namespace ghostcore
