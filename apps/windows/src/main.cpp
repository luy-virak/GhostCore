#include "capture/audio_loopback.hpp"
#include "capture/clipboard_watch.hpp"
#include "capture/dxgi_capture.hpp"
#include "capture/region_overlay.hpp"
#include "capture/whisper_engine.hpp"
#include "core/agent_controller.hpp"
#include "core/ai_worker.hpp"
#include "core/desktop_bridge.hpp"
#include "core/dpapi_vault.hpp"
#include "core/logger.hpp"
#include "core/overlay_window.hpp"
#include "core/raw_hotkeys.hpp"
#include "core/tray_icon.hpp"
#include "core/win32_raii.hpp"
#include "ghostcore/hud_state.hpp"
#include "ghostcore_ai/provider.hpp"
#include "ghostcore_ai/screen_agent.hpp"
#include "ghostcore_ai/sse_router.hpp"
#include "ghostcore_ai/tts_client.hpp"
#include "input/armed_typer.hpp"
#include "ui/dx11_renderer.hpp"
#include "ui/hud_imgui.hpp"
#include "ui/target_ring_overlay.hpp"
#include "ui/webview_host.hpp"

#include <Windows.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <thread>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hWnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam);

namespace {

constexpr int kInitialHudWidth = 460;
constexpr int kInitialHudHeight = 560;

void copyUtf8ToClipboard(const std::string& utf8Text) {
    if (utf8Text.empty()) {
        return;
    }

    const int wideLen = MultiByteToWideChar(
        CP_UTF8,
        0,
        utf8Text.data(),
        static_cast<int>(utf8Text.size()),
        nullptr,
        0);
    if (wideLen <= 0) {
        return;
    }

    if (OpenClipboard(nullptr) == FALSE) {
        return;
    }

    EmptyClipboard();

    const SIZE_T bytes = static_cast<SIZE_T>(wideLen + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem != nullptr) {
        auto* dst = static_cast<wchar_t*>(GlobalLock(mem));
        if (dst != nullptr) {
            MultiByteToWideChar(
                CP_UTF8,
                0,
                utf8Text.data(),
                static_cast<int>(utf8Text.size()),
                dst,
                wideLen);
            dst[wideLen] = L'\0';
            GlobalUnlock(mem);
            if (SetClipboardData(CF_UNICODETEXT, mem) == nullptr) {
                GlobalFree(mem);
            }
        } else {
            GlobalFree(mem);
        }
    }

    CloseClipboard();
}

// Long-lived application state preserved across Active Input Desktop switches.
struct PersistentAppSession {
    ghostcore::win32::DpapiVault vault;
    ghostcore::win32::AppConfig appConfig;
    ghostcore::HudState hudState{};
    ghostcore::win32::AiWorker aiWorker;
    ghostcore::win32::DxgiScreenCapturer screenCapturer;
    ghostcore::win32::ArmedTyper armedTyper;
    ghostcore::win32::AgentController agentController;
    ghostcore::win32::DesktopWatchdog desktopWatchdog;
    ghostcore::win32::AudioLoopback audioLoopback;
    ghostcore::win32::WhisperEngine whisperEngine;
    ghostcore_ai::TtsClient ttsClient;
    ghostcore::win32::WasapiWavPlayer wavPlayer;
    std::jthread ttsThread;
    std::atomic<bool> ttsCancel{false};

    std::string activeProvider;
    std::string currentStreamAccum;
    std::string captureStatus;
    std::string clipboardCandidate;
    std::string activeWebTab;

    std::atomic<bool> appExiting{false};
    std::atomic<bool> desktopSwitchPending{false};
    std::atomic<bool> forceImGuiMode{false};
    std::atomic<DWORD> activeUiThreadId{0};

    PersistentAppSession()
        : appConfig(vault.load()),
          agentController(screenCapturer, armedTyper),
          whisperEngine(audioLoopback) {
        hudState.setOpacity(appConfig.opacity);
    }

    void speakAnswerIfEnabled(const std::string& text) {
        if (!appConfig.tts.enabled || text.empty()) {
            return;
        }
        ttsCancel.store(true, std::memory_order_relaxed);
        wavPlayer.stop();
        if (ttsThread.joinable()) {
            ttsThread.join();
        }
        ttsCancel.store(false, std::memory_order_relaxed);
        const auto cfg = appConfig.tts;
        ttsThread = std::jthread([this, cfg, text](std::stop_token) {
            auto res = ttsClient.synthesize(cfg, text, ttsCancel);
            if (res.ok && !ttsCancel.load(std::memory_order_relaxed)) {
                wavPlayer.playWavAsync(std::move(res.wav_bytes));
            }
        });
    }

    void stopTts() noexcept {
        ttsCancel.store(true, std::memory_order_relaxed);
        wavPlayer.stop();
        if (ttsThread.joinable()) {
            ttsThread.request_stop();
            ttsThread.join();
        }
    }
};

std::string buildStateSyncJson(
    const PersistentAppSession& s,
    const ghostcore::win32::AgentSnapshot& agentSnap) {
    nlohmann::json providersJson = nlohmann::json::array();
    for (const auto& p : s.appConfig.providers) {
        providersJson.push_back({
            {"id", p.id},
            {"name", p.name},
            {"base_url", p.base_url},
            {"api_key", p.api_key},
            {"model", p.model},
            {"supports_vision", p.supports_vision},
            {"enabled", p.enabled},
            {"is_local", p.is_local},
            {"timeout_ms", p.timeout_ms},
        });
    }

    nlohmann::json presetsJson = nlohmann::json::array();
    for (const auto& pr : s.appConfig.presets) {
        presetsJson.push_back({
            {"id", pr.id},
            {"label", pr.label},
            {"system_prompt", pr.system_prompt},
            {"user_prefix", pr.user_prefix},
        });
    }

    nlohmann::json payload{
        {"visible", s.hudState.visible},
        {"captureProtected", s.hudState.captureProtected},
        {"clickThrough", s.hudState.clickThrough},
        {"quickTypeMode", s.hudState.quickTypeMode},
        {"opacity", s.hudState.opacity},
        {"testClickCount", s.hudState.testClickCount},
        {"watchClipboard", s.appConfig.watch_clipboard},
        {"typingCadenceMs", s.appConfig.typing_cadence_ms},
        {"followDesktopWatchdog", s.appConfig.follow_desktop_watchdog},
        {"isStreaming", s.aiWorker.isStreaming()},
        {"isTestingChain", s.aiWorker.isTestingChain()},
        {"isTypingArmed", s.armedTyper.isTyping()},
        {"armedCharCount", s.armedTyper.armedLength()},
        {"activeProvider", s.activeProvider},
        {"captureStatus", s.captureStatus},
        {"clipboardCandidate", s.clipboardCandidate},
        {"providers", std::move(providersJson)},
        {"presets", std::move(presetsJson)},
        {"activeWebTab", s.activeWebTab},
        {"audioActive", s.whisperEngine.isRunning()},
        {"audioStatus", s.whisperEngine.statusText()},
        {"ttsEnabled", s.appConfig.tts.enabled},
        {"agent",
         {
             {"running", agentSnap.running},
             {"waitingForApproval", agentSnap.waitingForApproval},
             {"statusText", agentSnap.statusText},
             {"stepLog", agentSnap.stepLog},
             {"pendingAction",
              {
                  {"action",
                   std::string(ghostcore_ai::action_type_to_string(
                       agentSnap.pendingAction.action))},
                  {"x_norm", agentSnap.pendingAction.x_norm},
                  {"y_norm", agentSnap.pendingAction.y_norm},
                  {"text", agentSnap.pendingAction.text},
                  {"label", agentSnap.pendingAction.label},
                  {"intent", agentSnap.pendingAction.intent},
                  {"confidence", agentSnap.pendingAction.confidence},
                  {"is_risky", agentSnap.pendingAction.is_risky},
              }},
         }},
    };

    nlohmann::json msg{
        {"type", "state_sync"},
        {"payload", std::move(payload)},
    };
    return msg.dump();
}

void runUiSessionOnManagedThread(HINSTANCE instance, PersistentAppSession& session) {
    session.activeUiThreadId.store(GetCurrentThreadId(), std::memory_order_release);

    // 1) Attach this UI thread to the active Win32 input desktop BEFORE creating any HWND.
    (void)ghostcore::win32::attachCurrentThreadToInputDesktop();

    // 2) Initialize STA COM on the UI thread with RAII cleanup.
    const ghostcore::win32::ScopedCom comGuard(COINIT_APARTMENTTHREADED);
    if (!comGuard.ok()) {
        session.appExiting.store(true);
        return;
    }

    ghostcore::win32::OverlayWindow overlay;
    ghostcore::win32::Dx11Renderer renderer;
    ghostcore::win32::TargetRingOverlay targetRingOverlay;
    ghostcore::win32::WebViewHost webViewHost;
    ghostcore::win32::HudImGui hudUi;
    ghostcore::win32::RawHotkeys rawHotkeys;
    ghostcore::win32::TrayIcon trayIcon;
    ghostcore::win32::RegionOverlay regionOverlay;
    ghostcore::win32::ClipboardWatch clipboardWatch;

    bool uiRunning = true;
    bool useWebView2 = false;
    bool stateDirty = true;

    if (!overlay.create(instance, kInitialHudWidth, kInitialHudHeight)) {
        session.appExiting.store(true);
        return;
    }

    // Immediately restore Capture Protection & visibility state across desktop respawns.
    overlay.setCaptureProtected(session.hudState.captureProtected);
    overlay.setClickThrough(session.hudState.clickThrough);
    overlay.setVisible(session.hudState.visible);

    if (!renderer.initialize(
            overlay.hwnd(),
            static_cast<std::uint32_t>(overlay.width()),
            static_cast<std::uint32_t>(overlay.height()))) {
        session.appExiting.store(true);
        return;
    }

    (void)targetRingOverlay.initialize(instance);

    overlay.setMessageHook([&](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (!useWebView2) {
            return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
        }
        return 0;
    });

    overlay.setResizeCallback([&](std::uint32_t width, std::uint32_t height) {
        renderer.resize(width, height);
        webViewHost.resize(static_cast<int>(width), static_cast<int>(height));
    });

    overlay.setMoveCallback([&]() {
        webViewHost.notifyParentWindowPositionChanged();
    });

    overlay.setCloseCallback([&]() {
        session.appExiting.store(true);
        uiRunning = false;
        PostQuitMessage(0);
    });

    auto pushStateToWebView = [&](const ghostcore::win32::AgentSnapshot& snap) {
        if (useWebView2 && webViewHost.isReady()) {
            webViewHost.postJsonMessage(buildStateSyncJson(session, snap));
        }
    };

    auto toggleCaptureProtection = [&]() {
        const bool next = !overlay.isCaptureProtected();
        overlay.setCaptureProtected(next);
        session.hudState.captureProtected = overlay.isCaptureProtected();
        stateDirty = true;
    };

    auto toggleClickThrough = [&]() {
        const bool next = !overlay.isClickThrough();
        overlay.setClickThrough(next);
        session.hudState.clickThrough = overlay.isClickThrough();
        stateDirty = true;
    };

    auto toggleVisibility = [&]() {
        const bool next = !overlay.isVisible();
        overlay.setVisible(next);
        if (useWebView2) {
            webViewHost.setVisible(next);
        }
        session.hudState.visible = overlay.isVisible();
        session.hudState.quickTypeMode = overlay.isQuickTypeMode();
        stateDirty = true;
    };

    auto setQuickTypeMode = [&](bool enabled, bool focusHudPrompt = false) {
        overlay.setQuickTypeMode(enabled);
        session.hudState.quickTypeMode = overlay.isQuickTypeMode();
        session.hudState.visible = overlay.isVisible();
        if (enabled && focusHudPrompt && useWebView2 && webViewHost.isReady()) {
            webViewHost.postJsonMessage(R"({"type":"quick_type_focus"})");
        }
        stateDirty = true;
    };

    auto toggleQuickType = [&]() {
        setQuickTypeMode(!overlay.isQuickTypeMode(), true);
    };

    auto triggerGlobalKillSwitch = [&]() {
        ghostcore_ai::trigger_agent_abort();
        session.aiWorker.cancel();
        session.armedTyper.abort();
        session.agentController.abort();
        session.stopTts();
        regionOverlay.cancel();
        targetRingOverlay.hide();
        stateDirty = true;
    };

    auto toggleLiveAudio = [&]() {
        if (session.whisperEngine.isRunning()) {
            session.whisperEngine.stop();
        } else {
            session.whisperEngine.start(session.appConfig.audio_include_mic);
        }
        stateDirty = true;
    };

    auto summarizeLast2Min = [&]() {
        const std::string transcript = session.whisperEngine.transcriptLastSeconds(120);
        ghostcore_ai::StreamRequest req{};
        req.messages.push_back({
            .role = "system",
            .text = "You are GhostCore. Summarize the last 2 minutes of live audio into crisp "
                    "bullet points and key action items.",
        });
        req.messages.push_back({
            .role = "user",
            .text = transcript.empty()
                ? "No speech has been transcribed yet in the last 2 minutes."
                : ("Live transcript (last 2 minutes):\n\n" + transcript),
        });
        session.currentStreamAccum.clear();
        hudUi.beginAnswerStream();
        if (useWebView2 && webViewHost.isReady()) {
            webViewHost.postJsonMessage(R"({"type":"stream_start"})");
        }
        session.aiWorker.startStream(session.appConfig.providers, std::move(req));
        stateDirty = true;
    };

    auto suggestAudioReply = [&]() {
        const std::string transcript = session.whisperEngine.transcriptLastSeconds(180);
        ghostcore_ai::StreamRequest req{};
        req.messages.push_back({
            .role = "system",
            .text = "You are GhostCore, a real-time meeting copilot. Suggest a concise, natural, "
                    "confident spoken reply to what was just said.",
        });
        req.messages.push_back({
            .role = "user",
            .text = transcript.empty()
                ? "No speech has been transcribed yet."
                : ("Recent conversation:\n\n" + transcript + "\n\nSuggest a crisp reply:"),
        });
        session.currentStreamAccum.clear();
        hudUi.beginAnswerStream();
        if (useWebView2 && webViewHost.isReady()) {
            webViewHost.postJsonMessage(R"({"type":"stream_start"})");
        }
        session.aiWorker.startStream(session.appConfig.providers, std::move(req));
        stateDirty = true;
    };

    auto startPromptStream = [&](const std::string& prompt,
                                 const ghostcore_ai::PresetPrompt* preset) {
        ghostcore_ai::StreamRequest req{};
        if (preset != nullptr && !preset->system_prompt.empty()) {
            req.messages.push_back(ghostcore_ai::ChatMessage{
                .role = "system",
                .text = preset->system_prompt,
            });
        }
        const std::string userText =
            (preset != nullptr ? preset->user_prefix : std::string{}) + prompt;
        req.messages.push_back(ghostcore_ai::ChatMessage{
            .role = "user",
            .text = userText,
        });
        hudUi.beginAnswerStream();
        if (useWebView2 && webViewHost.isReady()) {
            webViewHost.postJsonMessage(R"({"type":"stream_start"})");
        }
        session.aiWorker.startStream(session.appConfig.providers, std::move(req));
        stateDirty = true;
    };

    auto captureAndRouteVision = [&](std::optional<RECT> cropRect) {
        const auto captured = session.screenCapturer.capture(cropRect, 1280, 82);
        if (!captured.ok) {
            session.captureStatus = captured.error;
            hudUi.setCaptureStatus(captured.error);
            stateDirty = true;
            return;
        }

        char statusBuf[160]{};
        std::snprintf(
            statusBuf,
            sizeof(statusBuf),
            "Captured %dx%d JPEG (%.1f KB, %s) -> Vision AI",
            captured.width,
            captured.height,
            static_cast<double>(captured.jpegBytes.size()) / 1024.0,
            captured.usedGdiFallback ? "GDI" : "DXGI");
        session.captureStatus = statusBuf;
        hudUi.setCaptureStatus(statusBuf);

        if (!overlay.isVisible()) {
            overlay.setVisible(true);
            if (useWebView2) {
                webViewHost.setVisible(true);
            }
            session.hudState.visible = true;
        }

        const auto* preset = hudUi.activePreset(session.appConfig);
        ghostcore_ai::StreamRequest req{};
        req.needs_vision = true;

        if (preset != nullptr && !preset->system_prompt.empty()) {
            req.messages.push_back(ghostcore_ai::ChatMessage{
                .role = "system",
                .text = preset->system_prompt,
            });
        }

        const std::string promptText =
            (preset != nullptr ? preset->user_prefix : std::string{}) +
            "Analyze this screen capture and give a concise, actionable answer.";
        req.messages.push_back(ghostcore_ai::ChatMessage{
            .role = "user",
            .text = promptText,
            .image_base64_jpegs = {captured.base64Jpeg},
        });

        hudUi.beginAnswerStream();
        if (useWebView2 && webViewHost.isReady()) {
            webViewHost.postJsonMessage(R"({"type":"stream_start"})");
        }
        session.aiWorker.startStream(session.appConfig.providers, std::move(req));
        stateDirty = true;
    };

    auto requestQuit = [&]() {
        triggerGlobalKillSwitch();
        session.appExiting.store(true);
        uiRunning = false;
        PostQuitMessage(0);
    };

    // Initialize WebView2 Stitch UI unless we are in single-process ImGui fallback mode.
    if (!session.forceImGuiMode.load(std::memory_order_relaxed)) {
        (void)webViewHost.initialize(
            overlay.hwnd(),
            [&](const std::string& jsonUtf8) {
                const auto msg = nlohmann::json::parse(jsonUtf8, nullptr, false);
                if (msg.is_discarded() || !msg.is_object()) {
                    return;
                }
                const std::string type = msg.value("type", std::string{});

                if (type == "ui_ready") {
                    stateDirty = true;
                } else if (type == "begin_drag") {
                    overlay.beginDrag();
                } else if (type == "drag_move") {
                    overlay.updateDragFromCursor();
                    webViewHost.notifyParentWindowPositionChanged();
                } else if (type == "end_drag") {
                    overlay.endDrag();
                } else if (type == "toggle_capture_shield") {
                    toggleCaptureProtection();
                } else if (type == "toggle_click_through") {
                    toggleClickThrough();
                } else if (type == "toggle_quick_type") {
                    toggleQuickType();
                } else if (type == "enter_quick_type") {
                    setQuickTypeMode(true, false);
                } else if (type == "exit_quick_type") {
                    setQuickTypeMode(false, false);
                } else if (type == "hide_hud") {
                    overlay.setVisible(false);
                    webViewHost.setVisible(false);
                    session.hudState.visible = false;
                    session.hudState.quickTypeMode = false;
                    stateDirty = true;
                } else if (type == "set_opacity") {
                    session.hudState.setOpacity(msg.value("opacity", session.hudState.opacity));
                    session.appConfig.opacity = session.hudState.opacity;
                } else if (type == "test_click") {
                    session.hudState.incrementTestClicks();
                    stateDirty = true;
                } else if (type == "switch_to_imgui") {
                    session.forceImGuiMode.store(true, std::memory_order_relaxed);
                    webViewHost.closeWorkspace();
                    webViewHost.setVisible(false);
                    useWebView2 = false;
                } else if (type == "capture_full_screen") {
                    captureAndRouteVision(std::nullopt);
                } else if (type == "capture_region") {
                    (void)regionOverlay.start(instance, [&](const RECT& selectedRect) {
                        captureAndRouteVision(selectedRect);
                    });
                } else if (type == "submit_prompt") {
                    const std::string prompt = msg.value("prompt", std::string{});
                    const std::string presetId = msg.value("preset_id", std::string{});
                    const ghostcore_ai::PresetPrompt* preset = nullptr;
                    for (const auto& pr : session.appConfig.presets) {
                        if (pr.id == presetId) {
                            preset = &pr;
                            break;
                        }
                    }
                    session.hudState.submitQuickPrompt(prompt);
                    startPromptStream(prompt, preset);
                } else if (type == "submit_custom_messages") {
                    ghostcore_ai::StreamRequest req{};
                    const std::string sys = msg.value("system_prompt", std::string{});
                    const std::string usr = msg.value("user_prompt", std::string{});
                    if (!sys.empty()) {
                        req.messages.push_back({.role = "system", .text = sys});
                    }
                    req.messages.push_back({.role = "user", .text = usr});
                    hudUi.beginAnswerStream();
                    webViewHost.postJsonMessage(R"({"type":"stream_start"})");
                    session.aiWorker.startStream(session.appConfig.providers, std::move(req));
                    stateDirty = true;
                } else if (type == "cancel_stream") {
                    session.aiWorker.cancel();
                    stateDirty = true;
                } else if (type == "copy_text") {
                    const std::string text = msg.value("text", std::string{});
                    clipboardWatch.markSelfCopied(text);
                    copyUtf8ToClipboard(text);
                } else if (type == "arm_text") {
                    session.armedTyper.armUtf8(msg.value("text", std::string{}));
                    stateDirty = true;
                } else if (type == "type_armed_text") {
                    session.armedTyper.triggerTyping(session.appConfig.typing_cadence_ms);
                    stateDirty = true;
                } else if (type == "abort_all" || type == "abort_agent") {
                    triggerGlobalKillSwitch();
                } else if (type == "toggle_watch_clipboard") {
                    session.appConfig.watch_clipboard = msg.value("enabled", false);
                    clipboardWatch.setEnabled(session.appConfig.watch_clipboard);
                    stateDirty = true;
                } else if (type == "dismiss_clipboard") {
                    session.clipboardCandidate.clear();
                    hudUi.setClipboardCandidate({});
                    stateDirty = true;
                } else if (type == "save_config") {
                    if (msg.contains("providers") && msg["providers"].is_array()) {
                        std::vector<ghostcore_ai::ProviderConfig> updated;
                        for (const auto& item : msg["providers"]) {
                            ghostcore_ai::ProviderConfig p{};
                            p.id = item.value("id", std::string{});
                            p.name = item.value("name", std::string{});
                            p.base_url = item.value("base_url", std::string{});
                            p.api_key = item.value("api_key", std::string{});
                            p.model = item.value("model", std::string{});
                            p.supports_vision = item.value("supports_vision", false);
                            p.enabled = item.value("enabled", true);
                            p.is_local = item.value("is_local", false);
                            p.timeout_ms = item.value("timeout_ms", 12000);
                            updated.push_back(std::move(p));
                        }
                        if (!updated.empty()) {
                            session.appConfig.providers = std::move(updated);
                        }
                    }
                    session.appConfig.opacity =
                        ghostcore::clampOpacity(msg.value("opacity", session.appConfig.opacity));
                    session.hudState.setOpacity(session.appConfig.opacity);
                    session.appConfig.typing_cadence_ms =
                        msg.value("typing_cadence_ms", session.appConfig.typing_cadence_ms);
                    session.appConfig.watch_clipboard =
                        msg.value("watch_clipboard", session.appConfig.watch_clipboard);
                    session.appConfig.follow_desktop_watchdog = msg.value(
                        "follow_desktop_watchdog",
                        session.appConfig.follow_desktop_watchdog);

                    clipboardWatch.setEnabled(session.appConfig.watch_clipboard);
                    session.desktopWatchdog.setEnabled(session.appConfig.follow_desktop_watchdog);
                    (void)session.vault.save(session.appConfig);
                    stateDirty = true;
                } else if (type == "test_failover_chain") {
                    session.aiWorker.testFailoverChain(session.appConfig.providers);
                    stateDirty = true;
                } else if (type == "start_agent") {
                    const std::string goal = msg.value("goal", std::string{});
                    ghostcore::win32::AgentGuardrails g{};
                    if (msg.contains("guardrails") && msg["guardrails"].is_object()) {
                        const auto& gr = msg["guardrails"];
                        g.autoClickLoop = gr.value("autoClickLoop", false);
                        g.highlight400ms = gr.value("highlight400ms", true);
                        g.confirmRiskyActions = gr.value("confirmRiskyActions", true);
                        g.autoAdvance = gr.value("autoAdvance", true);
                        g.maxSteps = gr.value("maxSteps", 5);
                        g.cooldownMs = gr.value("cooldownMs", 1500);
                    }
                    session.agentController.startGoal(
                        goal,
                        session.appConfig.providers,
                        g,
                        session.appConfig.typing_cadence_ms);
                    stateDirty = true;
                } else if (type == "approve_agent") {
                    session.agentController.approvePendingAction();
                    stateDirty = true;
                } else if (type == "skip_agent") {
                    session.agentController.skipPendingAction();
                    stateDirty = true;
                } else if (type == "web_workspace_open") {
                    session.activeWebTab = msg.value("tab", std::string{});
                    const std::string url = msg.value("url", std::string{});
                    if (!url.empty()) {
                        webViewHost.openWorkspaceUrl(url);
                    }
                    stateDirty = true;
                } else if (type == "web_workspace_close") {
                    session.activeWebTab.clear();
                    webViewHost.closeWorkspace();
                    stateDirty = true;
                } else if (type == "web_workspace_arm_selection") {
                    webViewHost.armWorkspaceSelection();
                } else if (type == "toggle_live_audio") {
                    toggleLiveAudio();
                } else if (type == "summarize_last_2min") {
                    summarizeLast2Min();
                } else if (type == "suggest_audio_reply") {
                    suggestAudioReply();
                } else if (type == "toggle_tts") {
                    session.appConfig.tts.enabled = msg.value("enabled", false);
                    if (!session.appConfig.tts.enabled) {
                        session.stopTts();
                    }
                    stateDirty = true;
                }
            },
            [&](bool ready) {
                useWebView2 = ready && !session.forceImGuiMode.load(std::memory_order_relaxed);
                stateDirty = true;
            },
            [&](const std::string& selectedUtf8) {
                session.armedTyper.armUtf8(selectedUtf8);
                stateDirty = true;
            });
    }

    (void)clipboardWatch.start(instance, [&](const std::string& utf8Text) {
        session.clipboardCandidate = utf8Text;
        hudUi.setClipboardCandidate(utf8Text);
        if (!overlay.isVisible()) {
            overlay.setVisible(true);
            if (useWebView2) {
                webViewHost.setVisible(true);
            }
            session.hudState.visible = true;
        }
        stateDirty = true;
    });
    clipboardWatch.setEnabled(session.appConfig.watch_clipboard);

    (void)rawHotkeys.start(
        instance,
        ghostcore::win32::HotkeyCallbacks{
            .onToggleCaptureProtection = toggleCaptureProtection,
            .onToggleClickThrough = toggleClickThrough,
            .onToggleVisibility = toggleVisibility,
            .onToggleQuickType = toggleQuickType,
            .onCaptureFullScreen = [&]() { captureAndRouteVision(std::nullopt); },
            .onCaptureRegion = [&]() {
                (void)regionOverlay.start(instance, [&](const RECT& selectedRect) {
                    captureAndRouteVision(selectedRect);
                });
            },
            .onTypeArmedText = [&]() {
                session.armedTyper.triggerTyping(session.appConfig.typing_cadence_ms);
                stateDirty = true;
            },
            .onAbortTyping = triggerGlobalKillSwitch,
            .onEscapePressed = [&]() {
                if (session.armedTyper.isTyping()) {
                    session.armedTyper.abort();
                }
                if (regionOverlay.isActive()) {
                    regionOverlay.cancel();
                }
            },
            .onQuit = requestQuit,
        });

    (void)trayIcon.create(
        instance,
        ghostcore::win32::TrayCallbacks{
            .isVisible = [&]() { return overlay.isVisible(); },
            .isCaptureProtected = [&]() { return overlay.isCaptureProtected(); },
            .isClickThrough = [&]() { return overlay.isClickThrough(); },
            .onToggleVisibility = toggleVisibility,
            .onToggleCaptureShield = toggleCaptureProtection,
            .onToggleClickThrough = toggleClickThrough,
            .onResetPosition = [&]() { overlay.resetPositionToTopCenter(); },
            .onQuit = requestQuit,
        });

    const ghostcore::win32::HudActions hudActions{
        .onBeginDrag = [&]() { overlay.beginDrag(); },
        .onToggleCaptureProtection = toggleCaptureProtection,
        .onToggleClickThrough = toggleClickThrough,
        .onToggleQuickType = toggleQuickType,
        .onExitQuickType = [&]() { setQuickTypeMode(false); },
        .onHideHud = [&]() {
            overlay.setVisible(false);
            session.hudState.visible = false;
            session.hudState.quickTypeMode = false;
        },
        .onSubmitPrompt = startPromptStream,
        .onSubmitCustomMessages =
            [&](const std::string& systemPrompt, const std::string& userPrompt) {
                ghostcore_ai::StreamRequest req{};
                if (!systemPrompt.empty()) {
                    req.messages.push_back({.role = "system", .text = systemPrompt});
                }
                req.messages.push_back({.role = "user", .text = userPrompt});
                session.aiWorker.startStream(session.appConfig.providers, std::move(req));
            },
        .onCancelStream = [&]() { session.aiWorker.cancel(); },
        .onSaveConfig = [&]() {
            session.appConfig.opacity = session.hudState.opacity;
            (void)session.vault.save(session.appConfig);
        },
        .onTestFailoverChain = [&]() {
            session.aiWorker.testFailoverChain(session.appConfig.providers);
        },
        .onCopyToClipboard = [&](const std::string& text) {
            clipboardWatch.markSelfCopied(text);
            copyUtf8ToClipboard(text);
        },
        .onArmText = [&](const std::string& text) { session.armedTyper.armUtf8(text); },
        .onAbortTyping = triggerGlobalKillSwitch,
        .onToggleWatchClipboard = [&](bool enabled) { clipboardWatch.setEnabled(enabled); },
        .onStartAgent =
            [&](const std::string& goal, const ghostcore::win32::AgentGuardrails& guardrails) {
                session.agentController.startGoal(
                    goal,
                    session.appConfig.providers,
                    guardrails,
                    session.appConfig.typing_cadence_ms);
            },
        .onApproveAgentAction = [&]() { session.agentController.approvePendingAction(); },
        .onSkipAgentAction = [&]() { session.agentController.skipPendingAction(); },
        .onAbortAgent = triggerGlobalKillSwitch,
        .onToggleDesktopWatchdog = [&](bool enabled) {
            session.desktopWatchdog.setEnabled(enabled);
        },
        .onToggleLiveAudio = toggleLiveAudio,
        .onSummarizeLast2Min = summarizeLast2Min,
        .onSuggestAudioReply = suggestAudioReply,
    };

    std::string lastAgentStatus;
    bool lastAgentWaiting = false;
    bool lastStreaming = false;
    bool lastTesting = false;

    MSG msg{};
    while (uiRunning && !session.appExiting.load(std::memory_order_relaxed) &&
           !session.desktopSwitchPending.load(std::memory_order_relaxed)) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                uiRunning = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (!uiRunning || session.desktopSwitchPending.load(std::memory_order_relaxed)) {
            break;
        }

        if (overlay.isDragging()) {
            if (useWebView2) {
                overlay.updateDragFromCursor();
            } else {
                overlay.updateDrag();
            }
        }

        const auto aiEvents = session.aiWorker.drainEvents();
        if (!aiEvents.empty()) {
            hudUi.applyAiEvents(aiEvents);
            for (const auto& ev : aiEvents) {
                if (const auto* active = std::get_if<ghostcore::win32::AiProviderActiveEvent>(&ev)) {
                    session.activeProvider = active->provider_name;
                    if (useWebView2 && webViewHost.isReady()) {
                        webViewHost.postJsonMessage(
                            nlohmann::json{{"type", "stream_provider"},
                                           {"provider_name", active->provider_name}}
                                .dump());
                    }
                } else if (const auto* tok = std::get_if<ghostcore::win32::AiTokenEvent>(&ev)) {
                    session.currentStreamAccum.append(tok->token);
                    if (useWebView2 && webViewHost.isReady()) {
                        webViewHost.postJsonMessage(
                            nlohmann::json{{"type", "stream_token"}, {"token", tok->token}}.dump());
                    }
                } else if (const auto* fo = std::get_if<ghostcore::win32::AiFailoverEvent>(&ev)) {
                    if (useWebView2 && webViewHost.isReady()) {
                        webViewHost.postJsonMessage(
                            nlohmann::json{{"type", "stream_failover"},
                                           {"from", fo->from_name},
                                           {"to", fo->to_name},
                                           {"status_code", fo->status_code}}
                                .dump());
                    }
                } else if (const auto* done = std::get_if<ghostcore::win32::AiCompleteEvent>(&ev)) {
                    session.activeProvider = done->provider_name;
                    session.speakAnswerIfEnabled(session.currentStreamAccum);
                    session.currentStreamAccum.clear();
                    if (useWebView2 && webViewHost.isReady()) {
                        webViewHost.postJsonMessage(
                            nlohmann::json{{"type", "stream_complete"},
                                           {"provider_name", done->provider_name}}
                                .dump());
                    }
                } else if (const auto* err = std::get_if<ghostcore::win32::AiErrorEvent>(&ev)) {
                    session.currentStreamAccum.clear();
                    if (useWebView2 && webViewHost.isReady()) {
                        webViewHost.postJsonMessage(
                            nlohmann::json{{"type", "stream_error"}, {"message", err->message}}
                                .dump());
                    }
                } else if (const auto* test = std::get_if<ghostcore::win32::AiProviderTestEvent>(&ev)) {
                    if (useWebView2 && webViewHost.isReady()) {
                        const auto& r = test->result;
                        webViewHost.postJsonMessage(
                            nlohmann::json{
                                {"type", "provider_test"},
                                {"result",
                                 {{"provider_id", r.provider_id},
                                  {"provider_name", r.provider_name},
                                  {"reachable", r.reachable},
                                  {"status_code", r.status_code},
                                  {"latency_ms", r.latency_ms},
                                  {"detail", r.detail}}},
                            }
                                .dump());
                    }
                }
            }
            stateDirty = true;
        }

        const auto agentSnap = session.agentController.snapshot();
        if (agentSnap.showTargetRing) {
            targetRingOverlay.showTarget(
                agentSnap.targetPixelX,
                agentSnap.targetPixelY,
                agentSnap.targetConfidence,
                agentSnap.targetLabel,
                agentSnap.targetRisky);
        } else if (targetRingOverlay.isVisible()) {
            targetRingOverlay.hide();
        }

        const bool curStreaming = session.aiWorker.isStreaming();
        const bool curTesting = session.aiWorker.isTestingChain();
        if (agentSnap.statusText != lastAgentStatus ||
            agentSnap.waitingForApproval != lastAgentWaiting ||
            curStreaming != lastStreaming ||
            curTesting != lastTesting) {
            lastAgentStatus = agentSnap.statusText;
            lastAgentWaiting = agentSnap.waitingForApproval;
            lastStreaming = curStreaming;
            lastTesting = curTesting;
            stateDirty = true;
        }

        if (stateDirty) {
            pushStateToWebView(agentSnap);
            stateDirty = false;
        }

        if (!overlay.isVisible() && !agentSnap.running) {
            WaitMessage();
            continue;
        }

        if (overlay.isVisible()) {
            renderer.beginFrame();
            if (!useWebView2) {
                hudUi.render(
                    session.hudState,
                    session.appConfig,
                    curStreaming,
                    curTesting,
                    session.armedTyper.isTyping(),
                    session.armedTyper.armedLength(),
                    agentSnap,
                    hudActions);
            }
            renderer.endFrame();
        }
    }

    // Graceful deterministic teardown of desktop-bound handles before respawn or exit.
    webViewHost.shutdown();
    targetRingOverlay.shutdown();
    regionOverlay.cancel();
    clipboardWatch.stop();
    trayIcon.destroy();
    rawHotkeys.stop();
    renderer.shutdown();
    session.activeUiThreadId.store(0, std::memory_order_release);
}

}  // namespace

int WINAPI wWinMain(
    _In_ HINSTANCE instance,
    _In_opt_ HINSTANCE /*prevInstance*/,
    _In_ LPWSTR /*cmdLine*/,
    _In_ int /*showCmd*/) {
    // 1) Enable Per-Monitor DPI Awareness V2 and initialize rotating redacting logger + crash filter.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ghostcore::win32::Logger::initialize();
    ghostcore::win32::Logger::info("GhostCore starting up.");

    // 2) Initialize persistent in-memory state (survives Active Input Desktop switches).
    PersistentAppSession session;

    // 3) Start background Active Input Desktop watchdog (default OFF in settings).
    session.desktopWatchdog.start(
        session.appConfig.follow_desktop_watchdog,
        [&session](const std::wstring& /*newDesktopName*/) {
            // Fall back to pure single-process DX11/ImGui mode on the new desktop.
            session.forceImGuiMode.store(true, std::memory_order_release);
            session.desktopSwitchPending.store(true, std::memory_order_release);
            const DWORD uiTid = session.activeUiThreadId.load(std::memory_order_acquire);
            if (uiTid != 0) {
                PostThreadMessageW(uiTid, WM_QUIT, 0, 0);
            }
        });

    // 4) Run UI on a dedicated managed thread so it can re-attach cleanly on desktop switches.
    while (!session.appExiting.load(std::memory_order_acquire)) {
        session.desktopSwitchPending.store(false, std::memory_order_release);
        std::thread uiThread([instance, &session]() {
            runUiSessionOnManagedThread(instance, session);
        });
        uiThread.join();
    }

    // 5) Final process-level cleanup & encrypted vault persistence (<250ms clean exit).
    session.desktopWatchdog.stop();
    session.whisperEngine.stop();
    session.audioLoopback.stop();
    session.stopTts();
    session.agentController.shutdown();
    session.armedTyper.shutdown();
    session.aiWorker.shutdown();
    session.appConfig.opacity = session.hudState.opacity;
    (void)session.vault.save(session.appConfig);
    ghostcore_ai::shutdown_http_runtime();
    ghostcore::win32::Logger::info("GhostCore exited cleanly.");
    ghostcore::win32::Logger::shutdown();

    return 0;
}
