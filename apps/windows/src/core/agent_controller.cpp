#include "core/agent_controller.hpp"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>

namespace ghostcore::win32 {

AgentController::AgentController(DxgiScreenCapturer& capturer, ArmedTyper& typer)
    : capturer_(capturer), typer_(typer) {}

AgentController::~AgentController() {
    shutdown();
}

void AgentController::startGoal(
    std::string goal,
    std::vector<ghostcore_ai::ProviderConfig> providers,
    AgentGuardrails guardrails,
    int typingCadenceMs) {
    abort();
    if (workerThread_.joinable()) {
        workerThread_.join();
    }

    ghostcore_ai::reset_agent_abort();
    localCancel_.store(false, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        decision_ = Decision::None;
        snapshot_ = {};
        snapshot_.running = true;
        snapshot_.statusText = "Capturing screen...";
    }

    workerThread_ = std::jthread(
        [this,
         goal = std::move(goal),
         providers = std::move(providers),
         guardrails,
         typingCadenceMs](std::stop_token stopToken) {
            std::vector<std::string> history;
            const int maxSteps = std::clamp(guardrails.maxSteps, 1, 5);

            for (int step = 1; step <= maxSteps; ++step) {
                if (stopToken.stop_requested() ||
                    localCancel_.load(std::memory_order_relaxed) ||
                    ghostcore_ai::is_agent_aborted()) {
                    setStatus("Aborted (Ctrl+Shift+X)");
                    break;
                }

                setStatus("Step " + std::to_string(step) + ": Capturing screen...");
                const auto captured = capturer_.capture(std::nullopt, 1280, 82);
                if (!captured.ok) {
                    setStatus("Capture failed: " + captured.error);
                    break;
                }

                const int logicalW = std::max(1, static_cast<int>(
                    captured.monitorRect.right - captured.monitorRect.left));
                const int logicalH = std::max(1, static_cast<int>(
                    captured.monitorRect.bottom - captured.monitorRect.top));

                setStatus("Step " + std::to_string(step) + ": Planning vision action...");
                const auto planned = planner_.plan_next_step(
                    providers,
                    goal,
                    captured.base64Jpeg,
                    logicalW,
                    logicalH,
                    history,
                    {},
                    localCancel_);

                if (stopToken.stop_requested() ||
                    localCancel_.load(std::memory_order_relaxed) ||
                    ghostcore_ai::is_agent_aborted()) {
                    setStatus("Aborted (Ctrl+Shift+X)");
                    break;
                }

                if (!planned.valid()) {
                    setStatus("Planner error: " + planned.error_message);
                    appendLog("#" + std::to_string(step) + " [error] " + planned.error_message);
                    break;
                }

                if (planned.action == ghostcore_ai::ScreenActionType::Done) {
                    appendLog("#" + std::to_string(step) + " [done] " + planned.intent);
                    setStatus("Completed: " + planned.intent);
                    break;
                }

                if (planned.action == ghostcore_ai::ScreenActionType::AskUser) {
                    appendLog("#" + std::to_string(step) + " [ask_user] " + planned.intent);
                    setStatus("Needs input: " + planned.intent);
                    break;
                }

                const ghostcore_ai::ScreenRect monRect{
                    captured.monitorRect.left,
                    captured.monitorRect.top,
                    captured.monitorRect.right,
                    captured.monitorRect.bottom,
                };
                const ghostcore_ai::ScreenRect virtRect{
                    captured.virtualDesktopRect.left,
                    captured.virtualDesktopRect.top,
                    captured.virtualDesktopRect.right,
                    captured.virtualDesktopRect.bottom,
                };
                const auto targetPt = ghostcore_ai::norm_to_virtual_desktop_abs(
                    planned.x_norm,
                    planned.y_norm,
                    monRect,
                    virtRect);

                const bool mustConfirm =
                    !guardrails.autoClickLoop ||
                    (guardrails.confirmRiskyActions && planned.is_risky);

                {
                    std::lock_guard<std::mutex> lock(stateMutex_);
                    snapshot_.showTargetRing = true;
                    snapshot_.targetPixelX = targetPt.pixel_x;
                    snapshot_.targetPixelY = targetPt.pixel_y;
                    snapshot_.targetConfidence = planned.confidence;
                    snapshot_.targetLabel = planned.label;
                    snapshot_.targetRisky = planned.is_risky;
                    snapshot_.pendingAction = planned;
                    snapshot_.waitingForApproval = mustConfirm;
                    if (mustConfirm) {
                        snapshot_.statusText = planned.is_risky
                            ? "Paused (Risky action) - Confirm or Skip"
                            : "Preview & Confirm - Click Now or Skip";
                    } else {
                        snapshot_.statusText = "Highlighting target (400ms)...";
                    }
                    decision_ = Decision::None;
                }

                if (mustConfirm) {
                    std::unique_lock<std::mutex> lock(stateMutex_);
                    decisionCv_.wait(lock, [&]() {
                        return decision_ != Decision::None ||
                               stopToken.stop_requested() ||
                               localCancel_.load(std::memory_order_relaxed) ||
                               ghostcore_ai::is_agent_aborted();
                    });
                    const Decision chosen = decision_;
                    decision_ = Decision::None;
                    snapshot_.waitingForApproval = false;

                    if (chosen == Decision::Abort ||
                        stopToken.stop_requested() ||
                        localCancel_.load(std::memory_order_relaxed) ||
                        ghostcore_ai::is_agent_aborted()) {
                        snapshot_.showTargetRing = false;
                        snapshot_.statusText = "Aborted (Ctrl+Shift+X)";
                        break;
                    }
                    if (chosen == Decision::Skip) {
                        snapshot_.showTargetRing = false;
                        const std::string skipLine =
                            "#" + std::to_string(step) + " [skipped] " + planned.label;
                        lock.unlock();
                        appendLog(skipLine);
                        history.push_back(skipLine);
                        if (!guardrails.autoClickLoop || !guardrails.autoAdvance) {
                            setStatus("Skipped action.");
                            break;
                        }
                        continue;
                    }
                } else if (guardrails.highlight400ms) {
                    if (!sleepInterruptible(400)) {
                        setStatus("Aborted (Ctrl+Shift+X)");
                        break;
                    }
                }

                // Execute action
                setStatus(
                    "Executing " +
                    std::string(ghostcore_ai::action_type_to_string(planned.action)) +
                    " on " + planned.label + "...");

                bool execOk = false;
                switch (planned.action) {
                    case ghostcore_ai::ScreenActionType::Click:
                        execOk = mouseAgent_.clickAt(targetPt.abs_x, targetPt.abs_y);
                        break;
                    case ghostcore_ai::ScreenActionType::Type:
                        execOk = mouseAgent_.typeAt(
                            targetPt.abs_x,
                            targetPt.abs_y,
                            planned.text,
                            typer_,
                            typingCadenceMs);
                        break;
                    case ghostcore_ai::ScreenActionType::Scroll:
                        execOk = mouseAgent_.scrollAt(targetPt.abs_x, targetPt.abs_y, -360);
                        break;
                    default:
                        break;
                }

                {
                    std::lock_guard<std::mutex> lock(stateMutex_);
                    snapshot_.showTargetRing = false;
                }

                if (!execOk || ghostcore_ai::is_agent_aborted()) {
                    setStatus("Aborted (Ctrl+Shift+X)");
                    break;
                }

                char stepLine[256]{};
                std::snprintf(
                    stepLine,
                    sizeof(stepLine),
                    "#%d [%s] %s (%d%%)",
                    step,
                    std::string(ghostcore_ai::action_type_to_string(planned.action)).c_str(),
                    planned.label.empty() ? planned.intent.c_str() : planned.label.c_str(),
                    static_cast<int>(std::lround(planned.confidence * 100.0)));
                appendLog(stepLine);
                history.emplace_back(stepLine);

                if (!guardrails.autoClickLoop || !guardrails.autoAdvance || step >= maxSteps) {
                    setStatus("Step complete.");
                    break;
                }

                setStatus("Cooldown 1.5s before next step...");
                if (!sleepInterruptible(guardrails.cooldownMs)) {
                    setStatus("Aborted (Ctrl+Shift+X)");
                    break;
                }
            }

            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                snapshot_.running = false;
                snapshot_.waitingForApproval = false;
                snapshot_.showTargetRing = false;
            }
        });
}

void AgentController::approvePendingAction() {
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        decision_ = Decision::Approve;
    }
    decisionCv_.notify_all();
}

void AgentController::skipPendingAction() {
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        decision_ = Decision::Skip;
    }
    decisionCv_.notify_all();
}

void AgentController::abort() noexcept {
    ghostcore_ai::trigger_agent_abort();
    localCancel_.store(true, std::memory_order_relaxed);
    typer_.abort();
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        decision_ = Decision::Abort;
        snapshot_.showTargetRing = false;
        snapshot_.waitingForApproval = false;
    }
    decisionCv_.notify_all();
}

void AgentController::shutdown() noexcept {
    abort();
    if (workerThread_.joinable()) {
        workerThread_.request_stop();
        workerThread_.join();
    }
}

AgentSnapshot AgentController::snapshot() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return snapshot_;
}

void AgentController::appendLog(const std::string& line) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    snapshot_.stepLog.push_back(line);
    if (snapshot_.stepLog.size() > 16) {
        snapshot_.stepLog.erase(snapshot_.stepLog.begin());
    }
}

void AgentController::setStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    snapshot_.statusText = status;
}

bool AgentController::sleepInterruptible(int totalMs) const noexcept {
    int remaining = totalMs;
    while (remaining > 0) {
        if (localCancel_.load(std::memory_order_relaxed) ||
            ghostcore_ai::is_agent_aborted()) {
            return false;
        }
        const int slice = std::min(remaining, 15);
        std::this_thread::sleep_for(std::chrono::milliseconds(slice));
        remaining -= slice;
    }
    return true;
}

}  // namespace ghostcore::win32
