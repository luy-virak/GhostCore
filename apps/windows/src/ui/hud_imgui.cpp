#include "ui/hud_imgui.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <utility>

namespace ghostcore::win32 {

namespace {

// Base dark frosted glass color: #14161B
constexpr float kBaseR = 20.0f / 255.0f;
constexpr float kBaseG = 22.0f / 255.0f;
constexpr float kBaseB = 27.0f / 255.0f;

void drawStatusPill(
    const char* label,
    const ImVec4& bgColor,
    const ImVec4& textColor,
    const std::function<void()>& onClick = {}) {
    ImGui::PushStyleColor(ImGuiCol_Button, bgColor);
    ImGui::PushStyleColor(
        ImGuiCol_ButtonHovered,
        ImVec4(
            std::min(1.0f, bgColor.x + 0.06f),
            std::min(1.0f, bgColor.y + 0.06f),
            std::min(1.0f, bgColor.z + 0.06f),
            bgColor.w));
    ImGui::PushStyleColor(
        ImGuiCol_ButtonActive,
        ImVec4(
            std::min(1.0f, bgColor.x + 0.10f),
            std::min(1.0f, bgColor.y + 0.10f),
            std::min(1.0f, bgColor.z + 0.10f),
            bgColor.w));
    ImGui::PushStyleColor(ImGuiCol_Text, textColor);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f, 4.0f));

    if (ImGui::Button(label) && onClick) {
        onClick();
    }

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
}

bool inputStdString(
    const char* label,
    std::string& value,
    ImGuiInputTextFlags flags = 0,
    std::size_t maxLen = 256) {
    std::vector<char> buf(std::max(maxLen, value.size() + 64), '\0');
    std::memcpy(buf.data(), value.data(), value.size());
    if (ImGui::InputText(label, buf.data(), buf.size(), flags)) {
        value.assign(buf.data());
        return true;
    }
    return false;
}

std::string makeSingleLinePreview(std::string_view text, std::size_t maxChars = 48) {
    std::string out;
    out.reserve(std::min(text.size(), maxChars + 3));
    for (char c : text) {
        if (out.size() >= maxChars) {
            out.append("...");
            break;
        }
        out.push_back((c == '\r' || c == '\n' || c == '\t') ? ' ' : c);
    }
    return out;
}

}  // namespace

void HudImGui::applyTheme(float opacity) const {
    const float alpha = clampOpacity(opacity);

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 14.0f;
    style.ChildRounding = 10.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.WindowPadding = ImVec2(14.0f, 10.0f);
    style.FrameRounding = 8.0f;
    style.FrameBorderSize = 0.0f;
    style.GrabRounding = 8.0f;
    style.ItemSpacing = ImVec2(7.0f, 7.0f);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(kBaseR, kBaseG, kBaseB, alpha);
    colors[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.07f, 0.09f, alpha * 0.85f);
    colors[ImGuiCol_Border] = ImVec4(1.0f, 1.0f, 1.0f, 0.14f);
    colors[ImGuiCol_Text] = ImVec4(0.93f, 0.95f, 0.98f, 0.98f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.58f, 0.63f, 0.70f, 0.90f);

    colors[ImGuiCol_FrameBg] = ImVec4(0.14f, 0.16f, 0.21f, alpha * 0.90f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.18f, 0.21f, 0.27f, alpha * 0.95f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.22f, 0.26f, 0.34f, alpha);

    colors[ImGuiCol_SliderGrab] = ImVec4(0.30f, 0.88f, 0.76f, 0.95f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.42f, 0.95f, 0.84f, 1.00f);

    colors[ImGuiCol_Button] = ImVec4(0.16f, 0.19f, 0.25f, alpha * 0.95f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.26f, 0.34f, 0.98f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.27f, 0.32f, 0.42f, 1.00f);
}

void HudImGui::beginAnswerStream() {
    answerText_.clear();
    failoverBanner_.clear();
    errorBanner_.clear();
    autoScrollAnswer_ = true;
}

void HudImGui::setClipboardCandidate(std::string_view utf8Text) {
    clipboardCandidate_.assign(utf8Text.begin(), utf8Text.end());
}

void HudImGui::setCaptureStatus(std::string_view statusText) {
    captureStatusBanner_.assign(statusText.begin(), statusText.end());
}

const ghostcore_ai::PresetPrompt* HudImGui::activePreset(const AppConfig& config) const {
    if (config.presets.empty()) {
        return nullptr;
    }
    const int idx = std::clamp(
        selectedPresetIndex_,
        0,
        static_cast<int>(config.presets.size()) - 1);
    return &config.presets[idx];
}

void HudImGui::applyAiEvents(const std::vector<AiUiEvent>& events) {
    for (const auto& ev : events) {
        if (const auto* active = std::get_if<AiProviderActiveEvent>(&ev)) {
            activeProvider_ = active->provider_name;
        } else if (const auto* tok = std::get_if<AiTokenEvent>(&ev)) {
            answerText_.append(tok->token);
            autoScrollAnswer_ = true;
        } else if (const auto* fo = std::get_if<AiFailoverEvent>(&ev)) {
            char msg[256]{};
            if (fo->status_code > 0) {
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Auto-Failover: %s -> %s (HTTP %d)",
                    fo->from_name.c_str(),
                    fo->to_name.c_str(),
                    fo->status_code);
            } else {
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Auto-Failover: %s -> %s (timeout/network)",
                    fo->from_name.c_str(),
                    fo->to_name.c_str());
            }
            failoverBanner_ = msg;
        } else if (const auto* done = std::get_if<AiCompleteEvent>(&ev)) {
            activeProvider_ = done->provider_name;
        } else if (const auto* err = std::get_if<AiErrorEvent>(&ev)) {
            errorBanner_ = err->message;
        } else if (const auto* test = std::get_if<AiProviderTestEvent>(&ev)) {
            providerTests_[test->result.provider_id] = test->result;
        }
    }
}

void HudImGui::render(
    HudState& state,
    AppConfig& config,
    bool isStreaming,
    bool isTestingChain,
    bool isTypingArmed,
    std::size_t armedCharCount,
    const AgentSnapshot& agentSnapshot,
    const HudActions& actions) {
    applyTheme(state.opacity);

    const ImGuiIO& io = ImGui::GetIO();
    if (copiedToastTimer_ > 0.0f) {
        copiedToastTimer_ = std::max(0.0f, copiedToastTimer_ - io.DeltaTime);
    }
    if (armedToastTimer_ > 0.0f) {
        armedToastTimer_ = std::max(0.0f, armedToastTimer_ - io.DeltaTime);
    }

    const ImVec2 displaySize = io.DisplaySize;
    constexpr float kInset = 2.0f;
    ImGui::SetNextWindowPos(ImVec2(kInset, kInset), ImGuiCond_Always);
    ImGui::SetNextWindowSize(
        ImVec2(displaySize.x - (kInset * 2.0f), displaySize.y - (kInset * 2.0f)),
        ImGuiCond_Always);

    constexpr ImGuiWindowFlags kWindowFlags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("##GhostCoreHudRoot", nullptr, kWindowFlags)) {
        ImGui::End();
        return;
    }

    // 1) Top Grip Region for custom frameless dragging (no focus steal).
    {
        const ImVec2 gripStart = ImGui::GetCursorScreenPos();
        const float gripWidth = ImGui::GetContentRegionAvail().x - 168.0f;
        constexpr float kGripHeight = 20.0f;

        ImGui::InvisibleButton("##GhostCoreDragGrip", ImVec2(gripWidth, kGripHeight));
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
        if (ImGui::IsItemActivated() && actions.onBeginDrag) {
            actions.onBeginDrag();
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImU32 titleColor = ImGui::GetColorU32(ImVec4(0.92f, 0.95f, 0.98f, 0.95f));
        const ImU32 accentColor = ImGui::GetColorU32(ImVec4(0.30f, 0.88f, 0.76f, 0.95f));
        const ImU32 gripBarColor = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.22f));

        drawList->AddCircleFilled(
            ImVec2(gripStart.x + 6.0f, gripStart.y + kGripHeight * 0.5f),
            4.0f,
            accentColor);
        drawList->AddText(
            ImVec2(gripStart.x + 16.0f, gripStart.y + 2.0f),
            titleColor,
            "GhostCore");

        const float centerX = gripStart.x + (gripWidth * 0.5f);
        drawList->AddRectFilled(
            ImVec2(centerX - 18.0f, gripStart.y + 8.0f),
            ImVec2(centerX + 18.0f, gripStart.y + 12.0f),
            gripBarColor,
            2.0f);

        ImGui::SameLine();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 2.0f));
        if (ImGui::SmallButton(activeTab_ == HudTab::Hud ? "[HUD]" : "HUD")) {
            activeTab_ = HudTab::Hud;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(activeTab_ == HudTab::Agent ? "[Agent]" : "Agent")) {
            activeTab_ = HudTab::Agent;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(activeTab_ == HudTab::Settings ? "[Cfg]" : "Cfg")) {
            activeTab_ = HudTab::Settings;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(activeTab_ == HudTab::Help ? "[?]" : "How to use it")) {
            activeTab_ = (activeTab_ == HudTab::Help) ? HudTab::Hud : HudTab::Help;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("X") && actions.onHideHud) {
            actions.onHideHud();
        }
        ImGui::PopStyleVar();
    }

    // 2) Live Status Pills Row + Watch Clipboard + Test Click Counter
    {
        if (state.captureProtected) {
            drawStatusPill(
                "Hidden",
                ImVec4(0.09f, 0.34f, 0.28f, 0.92f),
                ImVec4(0.45f, 0.96f, 0.82f, 1.0f),
                actions.onToggleCaptureProtection);
        } else {
            drawStatusPill(
                "Visible",
                ImVec4(0.42f, 0.21f, 0.14f, 0.92f),
                ImVec4(1.00f, 0.72f, 0.52f, 1.0f),
                actions.onToggleCaptureProtection);
        }

        ImGui::SameLine();
        if (state.quickTypeMode) {
            drawStatusPill(
                "Typing",
                ImVec4(0.24f, 0.20f, 0.48f, 0.95f),
                ImVec4(0.80f, 0.76f, 1.00f, 1.0f),
                actions.onToggleQuickType);
        } else {
            drawStatusPill(
                "No-Focus",
                ImVec4(0.16f, 0.21f, 0.30f, 0.92f),
                ImVec4(0.76f, 0.84f, 0.96f, 1.0f),
                actions.onToggleQuickType);
        }

        ImGui::SameLine();
        if (state.clickThrough) {
            drawStatusPill(
                "Ghost",
                ImVec4(0.16f, 0.35f, 0.44f, 0.95f),
                ImVec4(0.62f, 0.94f, 1.00f, 1.0f),
                actions.onToggleClickThrough);
        } else {
            drawStatusPill(
                "Ghost",
                ImVec4(0.14f, 0.16f, 0.20f, 0.80f),
                ImVec4(0.55f, 0.60f, 0.68f, 0.90f),
                actions.onToggleClickThrough);
        }

        ImGui::SameLine();
        drawStatusPill(
            config.watch_clipboard ? "Clip:On" : "Clip:Off",
            config.watch_clipboard
                ? ImVec4(0.14f, 0.32f, 0.36f, 0.92f)
                : ImVec4(0.14f, 0.16f, 0.20f, 0.80f),
            config.watch_clipboard
                ? ImVec4(0.58f, 0.95f, 0.92f, 1.0f)
                : ImVec4(0.58f, 0.63f, 0.70f, 0.90f),
            [&]() {
                config.watch_clipboard = !config.watch_clipboard;
                if (actions.onToggleWatchClipboard) {
                    actions.onToggleWatchClipboard(config.watch_clipboard);
                }
            });

        ImGui::SameLine();
        char clickLabel[64]{};
        std::snprintf(
            clickLabel,
            sizeof(clickLabel),
            "Clicks:%llu",
            static_cast<unsigned long long>(state.testClickCount));
        if (ImGui::Button(clickLabel)) {
            state.incrementTestClicks();
        }
    }

    // 3) Opacity Slider (30% - 100%)
    {
        float opacityPercent = state.opacity * 100.0f;
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Opacity");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::SliderFloat("##OpacitySlider", &opacityPercent, 30.0f, 100.0f, "%.0f%%")) {
            state.setOpacity(opacityPercent / 100.0f);
            config.opacity = state.opacity;
        }
    }

    if (activeTab_ == HudTab::Help) {
        ImGui::Separator();
        ImGui::BeginChild("##HelpGuideImGui", ImVec2(0.0f, 0.0f), true);
        ImGui::TextColored(ImVec4(0.30f, 0.88f, 0.76f, 1.0f), "How to Use GhostCore");
        ImGui::TextWrapped("1. Open Settings (Cfg) to add your own API key (DPAPI encrypted) or use Local Ollama ($0).");
        ImGui::TextWrapped("2. Hidden (Ctrl+Shift+H): Hides HUD from screen shares & recordings.");
        ImGui::TextWrapped("3. No-Focus vs Typing (Ctrl+Shift+Space): Stay in No-Focus to avoid window.blur.");
        ImGui::TextWrapped("4. Ghost (Ctrl+Shift+I): Click-through mode. Press Ctrl+Shift+I or right-click Tray icon to exit.");
        ImGui::TextWrapped("5. Screen Vision: Ctrl+Shift+S (full monitor) or Ctrl+Shift+A (region crop).");
        ImGui::TextWrapped("6. Arm & Type: Click Arm Text, then Ctrl+Shift+V to type without touching clipboard.");
        ImGui::TextWrapped("7. Live Audio: Place ggml-base.en.bin in %%APPDATA%%\\GhostCore\\models\\ for offline transcription.");
        ImGui::TextWrapped("8. Kill Switch: Ctrl+Shift+X aborts AI, typing, TTS, and Agent immediately. Ctrl+Shift+Q quits.");
        ImGui::EndChild();
        prevQuickTypeMode_ = state.quickTypeMode;
        ImGui::End();
        return;
    }

    if (activeTab_ == HudTab::Settings) {
        renderSettingsPanel(config, isTestingChain, actions);
        prevQuickTypeMode_ = state.quickTypeMode;
        ImGui::End();
        return;
    }

    if (activeTab_ == HudTab::Agent) {
        renderAgentPanel(agentSnapshot, actions);
        prevQuickTypeMode_ = state.quickTypeMode;
        ImGui::End();
        return;
    }

    // 4) Preset Chips Row: Debug, Meeting, Translate
    if (!config.presets.empty()) {
        if (selectedPresetIndex_ < 0 ||
            selectedPresetIndex_ >= static_cast<int>(config.presets.size())) {
            selectedPresetIndex_ = 0;
        }

        for (int i = 0; i < static_cast<int>(config.presets.size()); ++i) {
            if (i > 0) {
                ImGui::SameLine();
            }
            const bool selected = (i == selectedPresetIndex_);
            const ImVec4 bg = selected
                ? ImVec4(0.18f, 0.36f, 0.42f, 0.95f)
                : ImVec4(0.14f, 0.16f, 0.21f, 0.85f);
            const ImVec4 fg = selected
                ? ImVec4(0.65f, 0.96f, 0.92f, 1.0f)
                : ImVec4(0.75f, 0.80f, 0.88f, 0.92f);

            drawStatusPill(config.presets[i].label.c_str(), bg, fg, [&, i]() {
                selectedPresetIndex_ = i;
                if (std::strlen(quickInputBuffer_.data()) > 0 && actions.onSubmitPrompt) {
                    beginAnswerStream();
                    actions.onSubmitPrompt(quickInputBuffer_.data(), &config.presets[i]);
                }
            });
        }

        if (isTypingArmed) {
            ImGui::SameLine();
            drawStatusPill(
                "Abort Typing (^X/Esc)",
                ImVec4(0.46f, 0.14f, 0.16f, 0.95f),
                ImVec4(1.0f, 0.76f, 0.76f, 1.0f),
                actions.onAbortTyping);
        } else if (armedCharCount > 0) {
            ImGui::SameLine();
            char armedBadge[64]{};
            std::snprintf(
                armedBadge,
                sizeof(armedBadge),
                "Armed:%zu (^V)",
                armedCharCount);
            ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.82f, 0.95f), "%s", armedBadge);
        }
    }

    // 4b) Non-Focus-Stealing Clipboard Action Chip Bar
    if (!clipboardCandidate_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.15f, 0.22f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.30f, 0.75f, 0.88f, 0.60f));
        ImGui::BeginChild(
            "##ClipboardActionBar",
            ImVec2(0.0f, 54.0f),
            true,
            ImGuiWindowFlags_NoScrollbar);

        const std::string preview = makeSingleLinePreview(clipboardCandidate_, 54);
        ImGui::TextDisabled("Clipboard: %s", preview.c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 16.0f);
        if (ImGui::SmallButton("x##DismissClip")) {
            clipboardCandidate_.clear();
        }

        auto runClipAction = [&](const char* sysPrompt, const char* prefix) {
            if (!actions.onSubmitCustomMessages) {
                return;
            }
            const std::string payload = std::string(prefix) + "\n\n" + clipboardCandidate_;
            clipboardCandidate_.clear();
            beginAnswerStream();
            actions.onSubmitCustomMessages(sysPrompt, payload);
        };

        if (ImGui::SmallButton("Explain")) {
            runClipAction(
                "You are GhostCore. Explain the following text clearly and concisely.",
                "Explain this:");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Translate")) {
            runClipAction(
                "You are GhostCore, a precise translator. Translate naturally into clear English "
                "(or if already English, clarify it cleanly).",
                "Translate this:");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Fix Code")) {
            runClipAction(
                "You are GhostCore, a senior software engineer. Identify bugs and return the "
                "minimal fixed code.",
                "Fix this code:");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Short Reply")) {
            runClipAction(
                "You are GhostCore. Draft a concise, natural, professional reply.",
                "Write a short reply to:");
        }

        ImGui::EndChild();
        ImGui::PopStyleColor(2);
    }

    // 4c) Screen Capture Status Banner
    if (!captureStatusBanner_.empty()) {
        ImGui::TextColored(
            ImVec4(0.55f, 0.88f, 0.98f, 0.95f),
            "%s",
            captureStatusBanner_.c_str());
    }

    // 5) Amber Auto-Failover Banner
    if (!failoverBanner_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.38f, 0.24f, 0.05f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.96f, 0.62f, 0.04f, 0.85f));
        ImGui::BeginChild(
            "##FailoverBanner",
            ImVec2(0.0f, 30.0f),
            true,
            ImGuiWindowFlags_NoScrollbar);
        ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.42f, 1.0f), "%s", failoverBanner_.c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 16.0f);
        if (ImGui::SmallButton("x##DismissFailover")) {
            failoverBanner_.clear();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
    }

    // Error Banner
    if (!errorBanner_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.36f, 0.10f, 0.12f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.94f, 0.27f, 0.27f, 0.80f));
        ImGui::BeginChild(
            "##ErrorBanner",
            ImVec2(0.0f, 30.0f),
            true,
            ImGuiWindowFlags_NoScrollbar);
        ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.72f, 1.0f), "%s", errorBanner_.c_str());
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
    }

    // 6) Scrollable Streamed Answer Card with Arm Text, Copy, and Stop
    {
        const float footerReserve = 62.0f;
        const float cardHeight = std::max(100.0f, ImGui::GetContentRegionAvail().y - footerReserve);

        ImGui::BeginChild("##AnswerCard", ImVec2(0.0f, cardHeight), true);

        if (!activeProvider_.empty()) {
            ImGui::TextColored(
                ImVec4(0.45f, 0.96f, 0.82f, 0.95f),
                "%s%s",
                activeProvider_.c_str(),
                isStreaming ? " (streaming...)" : "");
        } else {
            ImGui::TextDisabled("Answer Card (^S Screen | ^A Region | ^Space Type)");
        }

        const float rightButtonsWidth = isStreaming ? 186.0f : 138.0f;
        ImGui::SameLine(std::max(140.0f, ImGui::GetWindowContentRegionMax().x - rightButtonsWidth));

        if (isStreaming && actions.onCancelStream) {
            if (ImGui::SmallButton("Stop")) {
                actions.onCancelStream();
            }
            ImGui::SameLine();
        }

        const char* armLabel = (armedToastTimer_ > 0.0f) ? "Armed!" : "Arm Text";
        if (ImGui::SmallButton(armLabel) && !answerText_.empty() && actions.onArmText) {
            actions.onArmText(answerText_);
            armedToastTimer_ = 1.5f;
        }
        ImGui::SameLine();

        const char* copyLabel = (copiedToastTimer_ > 0.0f) ? "Copied!" : "Copy";
        if (ImGui::SmallButton(copyLabel) && !answerText_.empty() && actions.onCopyToClipboard) {
            actions.onCopyToClipboard(answerText_);
            copiedToastTimer_ = 1.5f;
        }

        ImGui::Separator();

        if (answerText_.empty()) {
            ImGui::TextDisabled(
                "Ready. Press Ctrl+Shift+S (screen), Ctrl+Shift+A (crop), or Ctrl+Shift+Space.");
        } else {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(answerText_.c_str());
            ImGui::PopTextWrapPos();
            if (autoScrollAnswer_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 24.0f) {
                ImGui::SetScrollHereY(1.0f);
            }
        }

        ImGui::EndChild();
    }

    // 7) Quick-Type Input Bar (releases focus immediately on Enter/Esc)
    {
        if (state.quickTypeMode && !prevQuickTypeMode_) {
            ImGui::SetKeyboardFocusHere();
        }

        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 62.0f);
        constexpr ImGuiInputTextFlags kInputFlags = ImGuiInputTextFlags_EnterReturnsTrue;
        const bool enterPressed = ImGui::InputTextWithHint(
            "##QuickTypeInput",
            state.quickTypeMode
                ? "Ask GhostCore... (Enter to send, Esc to release focus)"
                : "Press Ctrl+Shift+Space to Quick-Type...",
            quickInputBuffer_.data(),
            quickInputBuffer_.size(),
            kInputFlags);

        ImGui::SameLine();
        const bool sendClicked = ImGui::Button("Send", ImVec2(54.0f, 0.0f));

        if ((enterPressed || sendClicked) && std::strlen(quickInputBuffer_.data()) > 0) {
            const std::string prompt(quickInputBuffer_.data());
            state.submitQuickPrompt(prompt);
            quickInputBuffer_[0] = '\0';

            beginAnswerStream();
            if (actions.onSubmitPrompt) {
                actions.onSubmitPrompt(prompt, activePreset(config));
            }
            if (state.quickTypeMode && actions.onExitQuickType) {
                actions.onExitQuickType();
            }
        } else if (state.quickTypeMode && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            if (actions.onExitQuickType) {
                actions.onExitQuickType();
            }
        }
    }

    ImGui::TextDisabled("^Shift: [S] Screen [A] Crop [V] Type [X] Abort [H] Shield [Q] Quit");

    prevQuickTypeMode_ = state.quickTypeMode;
    ImGui::End();
}

void HudImGui::renderAgentPanel(
    const AgentSnapshot& agentSnapshot,
    const HudActions& actions) {
    ImGui::Separator();

    // Mode selector: Preview & Confirm (default) vs. Auto-Click Loop (max 5 steps, 1.5s cooldown)
    {
        drawStatusPill(
            "Preview & Confirm",
            !agentGuardrails_.autoClickLoop
                ? ImVec4(0.16f, 0.36f, 0.42f, 0.95f)
                : ImVec4(0.14f, 0.16f, 0.21f, 0.85f),
            !agentGuardrails_.autoClickLoop
                ? ImVec4(0.65f, 0.96f, 0.92f, 1.0f)
                : ImVec4(0.70f, 0.76f, 0.84f, 0.90f),
            [&]() { agentGuardrails_.autoClickLoop = false; });

        ImGui::SameLine();
        drawStatusPill(
            "Auto-Click Loop (5x)",
            agentGuardrails_.autoClickLoop
                ? ImVec4(0.40f, 0.24f, 0.08f, 0.95f)
                : ImVec4(0.14f, 0.16f, 0.21f, 0.85f),
            agentGuardrails_.autoClickLoop
                ? ImVec4(1.00f, 0.82f, 0.46f, 1.0f)
                : ImVec4(0.70f, 0.76f, 0.84f, 0.90f),
            [&]() { agentGuardrails_.autoClickLoop = true; });
    }

    // Guardrail toggles
    {
        ImGui::Checkbox("Highlight 400ms", &agentGuardrails_.highlight400ms);
        ImGui::SameLine();
        ImGui::Checkbox("Confirm Risky Actions", &agentGuardrails_.confirmRiskyActions);
        ImGui::SameLine();
        ImGui::Checkbox("Auto-Advance", &agentGuardrails_.autoAdvance);
    }

    // Goal input + Run Agent
    {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 86.0f);
        const bool enterRun = ImGui::InputTextWithHint(
            "##AgentGoalInput",
            "Goal: e.g. Click Settings -> Enable Dark Mode",
            agentGoalBuffer_.data(),
            agentGoalBuffer_.size(),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        const bool clickedRun = ImGui::Button("Run Agent", ImVec2(78.0f, 0.0f));
        if ((enterRun || clickedRun) && !agentSnapshot.running &&
            std::strlen(agentGoalBuffer_.data()) > 0 && actions.onStartAgent) {
            actions.onStartAgent(agentGoalBuffer_.data(), agentGuardrails_);
        }
    }

    // Status + Pending Action Preview Card
    {
        ImGui::TextColored(
            ImVec4(0.58f, 0.90f, 0.96f, 0.95f),
            "Status: %s",
            agentSnapshot.statusText.c_str());

        if (agentSnapshot.waitingForApproval) {
            const auto& act = agentSnapshot.pendingAction;
            ImGui::PushStyleColor(
                ImGuiCol_ChildBg,
                act.is_risky
                    ? ImVec4(0.38f, 0.20f, 0.06f, 0.92f)
                    : ImVec4(0.08f, 0.14f, 0.18f, 0.92f));
            ImGui::PushStyleColor(
                ImGuiCol_Border,
                act.is_risky
                    ? ImVec4(0.98f, 0.65f, 0.14f, 0.90f)
                    : ImVec4(0.24f, 0.92f, 0.84f, 0.75f));

            ImGui::BeginChild("##PendingActionCard", ImVec2(0.0f, 78.0f), true);
            ImGui::Text(
                "%s: %s (%.0f%%)%s",
                std::string(ghostcore_ai::action_type_to_string(act.action)).c_str(),
                act.label.c_str(),
                act.confidence * 100.0,
                act.is_risky ? "  [RISKY]" : "");
            if (!act.intent.empty()) {
                ImGui::TextDisabled("%s", act.intent.c_str());
            }

            if (ImGui::Button("Click Now") && actions.onApproveAgentAction) {
                actions.onApproveAgentAction();
            }
            ImGui::SameLine();
            if (ImGui::Button("Skip") && actions.onSkipAgentAction) {
                actions.onSkipAgentAction();
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);
        }
    }

    // Compact 3-line Step Log
    {
        ImGui::BeginChild("##AgentStepLog", ImVec2(0.0f, 76.0f), true);
        ImGui::TextDisabled("Step Log (last 3):");
        const auto& log = agentSnapshot.stepLog;
        const std::size_t startIdx = (log.size() > 3) ? (log.size() - 3) : 0;
        if (log.empty()) {
            ImGui::TextDisabled("No steps executed yet.");
        } else {
            for (std::size_t i = startIdx; i < log.size(); ++i) {
                ImGui::TextUnformatted(log[i].c_str());
            }
        }
        ImGui::EndChild();
    }

    // Prominent Red Global Kill Switch button
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.12f, 0.14f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.82f, 0.16f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.92f, 0.20f, 0.22f, 1.0f));
        if (ImGui::Button("Abort (Ctrl+Shift+X)", ImVec2(ImGui::GetContentRegionAvail().x, 30.0f)) &&
            actions.onAbortAgent) {
            actions.onAbortAgent();
        }
        ImGui::PopStyleColor(3);
    }
}

void HudImGui::renderSettingsPanel(
    AppConfig& config,
    bool isTestingChain,
    const HudActions& actions) {
    ImGui::Separator();

    // Typing Cadence, Clipboard Watch, & Desktop Watchdog controls
    {
        if (ImGui::Checkbox("Watch Clipboard", &config.watch_clipboard) &&
            actions.onToggleWatchClipboard) {
            actions.onToggleWatchClipboard(config.watch_clipboard);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Speak Answers (TTS)", &config.tts.enabled);

        if (ImGui::Checkbox(
                "Follow Active Input Desktop Watchdog",
                &config.follow_desktop_watchdog) &&
            actions.onToggleDesktopWatchdog) {
            actions.onToggleDesktopWatchdog(config.follow_desktop_watchdog);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Toggle Live Audio") && actions.onToggleLiveAudio) {
            actions.onToggleLiveAudio();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Summarize 2m") && actions.onSummarizeLast2Min) {
            actions.onSummarizeLast2Min();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Suggest Reply") && actions.onSuggestAudioReply) {
            actions.onSuggestAudioReply();
        }

        if (ImGui::SmallButton("Instant (0ms)")) {
            config.typing_cadence_ms = 0;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Natural (25-55ms)")) {
            config.typing_cadence_ms = 40;
        }

        const char* cadenceFmt =
            (config.typing_cadence_ms == 0) ? "Instant (0 ms/char)" : "Natural (~%d ms/char)";
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::SliderInt("##TypingCadence", &config.typing_cadence_ms, 0, 80, cadenceFmt);
    }

    // Provider chain actions
    if (ImGui::Button("+ Add Provider")) {
        ghostcore_ai::ProviderConfig custom{};
        custom.id = "custom-" + std::to_string(nextCustomProviderSeq_++);
        custom.name = "Custom Provider";
        custom.base_url = "https://api.openai.com/v1";
        custom.model = "gpt-4o-mini";
        custom.supports_vision = false;
        custom.enabled = true;
        custom.is_local = false;
        custom.timeout_ms = 12000;
        config.providers.push_back(std::move(custom));
    }
    ImGui::SameLine();
    if (ImGui::Button(isTestingChain ? "Testing..." : "Test Failover Chain") &&
        !isTestingChain && actions.onTestFailoverChain) {
        providerTests_.clear();
        actions.onTestFailoverChain();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Vault") && actions.onSaveConfig) {
        actions.onSaveConfig();
    }

    ImGui::BeginChild("##ProvidersSettingsList", ImVec2(0.0f, 0.0f), true);

    int swapUpIndex = -1;
    int swapDownIndex = -1;
    int deleteIndex = -1;

    for (int i = 0; i < static_cast<int>(config.providers.size()); ++i) {
        auto& p = config.providers[i];
        ImGui::PushID(i);

        ImGui::Checkbox("##Enabled", &p.enabled);
        ImGui::SameLine();
        ImGui::Text("#%d %s", i + 1, p.name.c_str());

        if (const auto it = providerTests_.find(p.id); it != providerTests_.end()) {
            ImGui::SameLine();
            const auto& r = it->second;
            if (r.reachable) {
                ImGui::TextColored(
                    ImVec4(0.45f, 0.96f, 0.82f, 1.0f),
                    "[OK %.0fms]",
                    r.latency_ms);
            } else {
                ImGui::TextColored(
                    ImVec4(1.0f, 0.56f, 0.52f, 1.0f),
                    "[%s]",
                    r.detail.c_str());
            }
        }

        ImGui::SameLine(std::max(260.0f, ImGui::GetWindowContentRegionMax().x - 110.0f));
        if (ImGui::SmallButton("Up") && i > 0) {
            swapUpIndex = i;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Dn") && i + 1 < static_cast<int>(config.providers.size())) {
            swapDownIndex = i;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Del") && config.providers.size() > 1) {
            deleteIndex = i;
        }

        inputStdString("Name", p.name);
        inputStdString("Base URL", p.base_url);
        inputStdString("Model", p.model);
        inputStdString("API Key", p.api_key, ImGuiInputTextFlags_Password);
        ImGui::Checkbox("Vision", &p.supports_vision);
        ImGui::SameLine();
        ImGui::Checkbox("Local", &p.is_local);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        ImGui::InputInt("Timeout(ms)", &p.timeout_ms, 0, 0);
        if (p.timeout_ms < 1000) {
            p.timeout_ms = 1000;
        }

        ImGui::Separator();
        ImGui::PopID();
    }

    if (swapUpIndex > 0) {
        std::swap(config.providers[swapUpIndex], config.providers[swapUpIndex - 1]);
    } else if (swapDownIndex >= 0 &&
               swapDownIndex + 1 < static_cast<int>(config.providers.size())) {
        std::swap(config.providers[swapDownIndex], config.providers[swapDownIndex + 1]);
    } else if (deleteIndex >= 0 && deleteIndex < static_cast<int>(config.providers.size())) {
        config.providers.erase(config.providers.begin() + deleteIndex);
    }

    ImGui::EndChild();
}

}  // namespace ghostcore::win32
