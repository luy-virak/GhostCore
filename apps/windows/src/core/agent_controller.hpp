#pragma once

#include "capture/dxgi_capture.hpp"
#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/screen_agent.hpp"
#include "input/armed_typer.hpp"
#include "input/mouse_agent.hpp"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ghostcore::win32 {

struct AgentGuardrails {
    bool autoClickLoop = false;       // false = Preview & Confirm (default), true = Auto-Click Loop
    bool highlight400ms = true;       // Show glowing target ring for 400ms before clicking
    bool confirmRiskyActions = true;  // Pause risky actions even in Auto-Click Loop
    bool autoAdvance = true;          // Continue to next step automatically in Auto-Click Loop
    int maxSteps = 5;
    int cooldownMs = 1500;
};

struct AgentSnapshot {
    bool running = false;
    bool waitingForApproval = false;
    bool showTargetRing = false;
    int targetPixelX = 0;
    int targetPixelY = 0;
    double targetConfidence = 0.0;
    std::string targetLabel;
    bool targetRisky = false;
    ghostcore_ai::PlannedAction pendingAction{};
    std::string statusText = "Idle";
    std::vector<std::string> stepLog;
};

class AgentController final {
public:
    AgentController(DxgiScreenCapturer& capturer, ArmedTyper& typer);
    ~AgentController();

    AgentController(const AgentController&) = delete;
    AgentController& operator=(const AgentController&) = delete;

    void startGoal(
        std::string goal,
        std::vector<ghostcore_ai::ProviderConfig> providers,
        AgentGuardrails guardrails,
        int typingCadenceMs);

    void approvePendingAction();
    void skipPendingAction();
    void abort() noexcept;
    void shutdown() noexcept;

    [[nodiscard]] AgentSnapshot snapshot() const;

private:
    enum class Decision {
        None,
        Approve,
        Skip,
        Abort,
    };

    void appendLog(const std::string& line);
    void setStatus(const std::string& status);
    [[nodiscard]] bool sleepInterruptible(int totalMs) const noexcept;

    DxgiScreenCapturer& capturer_;
    ArmedTyper& typer_;
    MouseAgent mouseAgent_;
    ghostcore_ai::ScreenAgentPlanner planner_;

    std::jthread workerThread_;
    std::atomic<bool> localCancel_{false};

    mutable std::mutex stateMutex_;
    std::condition_variable decisionCv_;
    Decision decision_ = Decision::None;
    AgentSnapshot snapshot_{};
};

}  // namespace ghostcore::win32
