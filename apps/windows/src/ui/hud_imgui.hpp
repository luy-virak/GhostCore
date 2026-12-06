#pragma once

#include "core/agent_controller.hpp"
#include "core/ai_worker.hpp"
#include "core/dpapi_vault.hpp"
#include "ghostcore/hud_state.hpp"
#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/sse_router.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ghostcore::win32 {

struct HudActions {
    std::function<void()> onBeginDrag;
    std::function<void()> onToggleCaptureProtection;
    std::function<void()> onToggleClickThrough;
    std::function<void()> onToggleQuickType;
    std::function<void()> onExitQuickType;
    std::function<void()> onHideHud;
    std::function<void(const std::string& prompt, const ghostcore_ai::PresetPrompt* preset)>
        onSubmitPrompt;
    std::function<void(const std::string& systemPrompt, const std::string& userPrompt)>
        onSubmitCustomMessages;
    std::function<void()> onCancelStream;
    std::function<void()> onSaveConfig;
    std::function<void()> onTestFailoverChain;
    std::function<void(const std::string& text)> onCopyToClipboard;
    std::function<void(const std::string& text)> onArmText;
    std::function<void()> onAbortTyping;
    std::function<void(bool enabled)> onToggleWatchClipboard;
    std::function<void(const std::string& goal, const AgentGuardrails& guardrails)> onStartAgent;
    std::function<void()> onApproveAgentAction;
    std::function<void()> onSkipAgentAction;
    std::function<void()> onAbortAgent;
    std::function<void(bool enabled)> onToggleDesktopWatchdog;
    std::function<void()> onToggleLiveAudio;
    std::function<void()> onSummarizeLast2Min;
    std::function<void()> onSuggestAudioReply;
};

enum class HudTab {
    Hud,
    Agent,
    Settings,
    Help,
};

class HudImGui final {
public:
    void applyTheme(float opacity) const;
    void applyAiEvents(const std::vector<AiUiEvent>& events);
    void beginAnswerStream();

    void setClipboardCandidate(std::string_view utf8Text);
    void setCaptureStatus(std::string_view statusText);

    [[nodiscard]] const ghostcore_ai::PresetPrompt* activePreset(const AppConfig& config) const;

    void render(
        HudState& state,
        AppConfig& config,
        bool isStreaming,
        bool isTestingChain,
        bool isTypingArmed,
        std::size_t armedCharCount,
        const AgentSnapshot& agentSnapshot,
        const HudActions& actions);

    [[nodiscard]] bool isSettingsOpen() const noexcept { return activeTab_ == HudTab::Settings; }

private:
    void renderAgentPanel(
        const AgentSnapshot& agentSnapshot,
        const HudActions& actions);
    void renderSettingsPanel(
        AppConfig& config,
        bool isTestingChain,
        const HudActions& actions);

    bool prevQuickTypeMode_ = false;
    HudTab activeTab_ = HudTab::Hud;
    int selectedPresetIndex_ = 0;

    std::array<char, 1024> quickInputBuffer_{};
    std::array<char, 512> agentGoalBuffer_{};
    AgentGuardrails agentGuardrails_{};

    // Answer card state
    std::string activeProvider_;
    std::string answerText_;
    std::string failoverBanner_;
    std::string errorBanner_;
    std::string captureStatusBanner_;
    bool autoScrollAnswer_ = true;
    float copiedToastTimer_ = 0.0f;
    float armedToastTimer_ = 0.0f;

    // Silent clipboard watcher chip state
    std::string clipboardCandidate_;

    // Per-provider chain test results keyed by provider id
    std::unordered_map<std::string, ghostcore_ai::ProviderTestResult> providerTests_;
    int nextCustomProviderSeq_ = 1;
};

}  // namespace ghostcore::win32
