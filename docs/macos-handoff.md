# GhostCore macOS Handoff Guide

`libs/ghostcore_ai/` is strictly standard **C++20** (`libcurl` + `nlohmann/json`) with **zero `<windows.h>` or Win32 dependencies**. Spinning up `apps/macos/` links `ghostcore::ai` directly via CMake and bridges into Swift/Objective-C++ (`.mm`) for AppKit, WebKit, ScreenCaptureKit, CoreAudio, Keychain, and CGEvent.

---

## 1. Public `libs/ghostcore_ai/` Headers

| Header | Responsibility | Key Types & Functions |
| :--- | :--- | :--- |
| `include/ghostcore/hud_state.hpp` | Shared HUD flags, opacity clamping (`30%`–`100%`), test click counter, JSON persistence | `HudState`, `clampOpacity()`, `toJson()`, `fromJson()` |
| `include/ghostcore_ai/provider.hpp` | Multi-AI provider definitions, multimodal `ChatMessage` (text + base64 JPEG), presets | `ProviderConfig`, `ChatMessage`, `PresetPrompt`, `default_providers()`, `default_presets()` |
| `include/ghostcore_ai/sse_router.hpp` | OpenAI-compatible `/chat/completions` streaming client, partial-chunk SSE parser, vision filtering, HTTP `429`/`402`/`5xx`/timeout auto-failover, latency probe | `IHttpTransport`, `CurlHttpTransport`, `SseLineParser`, `SseRouter::stream_chat()`, `SseRouter::test_provider()`, `shutdown_http_runtime()` |
| `include/ghostcore_ai/encoding.hpp` | In-RAM RFC 4648 Base64 encoding and UTF-8 → UTF-16 typing normalization (English, Chinese, Khmer, emoji, CRLF→LF) | `base64_encode()`, `normalize_utf8_to_utf16_for_typing()` |
| `include/ghostcore_ai/screen_agent.hpp` | Strict-JSON vision-to-action planner, local risky-verb guardrails (`Submit`, `Delete`, `Purchase`, `Pay`, `Confirm`, `Send`), normalized coordinate math, global kill switch | `ScreenAgentPlanner`, `PlannedAction`, `contains_risky_keyword()`, `norm_to_virtual_desktop_abs()`, `g_agent_abort`, `trigger_agent_abort()` |
| `include/ghostcore_ai/tts_client.hpp` | OpenAI-compatible `/v1/audio/speech` client targeting local `$0` TTS servers (Qwen3-TTS, Fun-CosyVoice 3, Chatterbox) | `TtsConfig`, `TtsResult`, `TtsClient::synthesize()` |

---

## 2. Windows → macOS Subsystem Mapping

| GhostCore Feature | Windows (`apps/windows`) | macOS (`apps/macos`) |
| :--- | :--- | :--- |
| **Non-Activating Stealth Floating HUD** | `WS_POPUP` + `WS_EX_TOPMOST \| WS_EX_NOACTIVATE \| WS_EX_TOOLWINDOW \| WS_EX_LAYERED` + `WM_MOUSEACTIVATE → MA_NOACTIVATE` | `NSPanel` with `NSWindowStyleMaskNonactivatingPanel \| NSWindowStyleMaskBorderless`, `level = .floating` / `.statusBar`, `collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]`, `hidesOnDeactivate = false` |
| **Screen-Capture Protection** | `SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)` (cached) | `panel.sharingType = .none` (toggled to `.readOnly` when Capture Shield is off) |
| **Click-Through / Ghost Mode** | `WS_EX_TRANSPARENT` | `panel.ignoresMouseEvents = true` |
| **Frosted Glass & Stitch UI** | Edge WebView2 (`ICoreWebView2Controller`, `https://ghosthud.local` → `web_ui/dist`) + Dear ImGui DX11 fallback | `NSVisualEffectView` (`.hudWindow` material) + `WKWebView` using `WKURLSchemeHandler` (`ghosthud://`) serving the exact same `web_ui/dist` bundle, with `WKScriptMessageHandler` bridging `postMessage` |
| **Global Hotkeys** | Raw Input (`RIDEV_INPUTSINK` on `HWND_MESSAGE`) | `CGEventTapCreate` (`kCGHIDEventTap`, `kCGEventKeyDown`) or `RegisterEventHotKey` (Carbon) — requires Input Monitoring / Accessibility permission |
| **Encrypted API Key Vault** | Win32 DPAPI (`CryptProtectData` / `CryptUnprotectData`) + `%APPDATA%\GhostCore\config.json` | macOS Keychain Services (`SecItemAdd` / `SecItemCopyMatching` / `SecItemUpdate`) for `api_key` values + `~/Library/Application Support/GhostCore/config.json` |
| **GPU Screen Vision** | DXGI `IDXGIOutputDuplication` + GDI `BitBlt` fallback | **ScreenCaptureKit** (`SCShareableContent` + `SCScreenshotManager.captureImage`) → `CGImage` → JPEG in memory (`NSBitmapImageRep` / `CGImageDestination`) → `ghostcore_ai::base64_encode()` |
| **Offline Live System Audio** | WASAPI Loopback (`AUDCLNT_STREAMFLAGS_LOOPBACK`) + `whisper.cpp` | **ScreenCaptureKit** audio stream (`SCStreamConfiguration.capturesAudio = true`) + `AVAudioEngine` mic tap → 16 kHz mono ring buffer → `whisper.cpp` (with Metal acceleration via `GGML_METAL=ON`) |
| **Local TTS WAV Playback** | WASAPI `IAudioRenderClient` | `AVAudioPlayer(data: wavData)` (zero temp files) |
| **Silent Clipboard Listener** | `AddClipboardFormatListener` (`WM_CLIPBOARDUPDATE`) | Timer polling `NSPasteboard.general.changeCount` (every 300ms) ignoring self-copied strings |
| **Clipboard-Free Armed Typer** | `SendInput(KEYEVENTF_UNICODE)` | `CGEvent(keyboardEventSource: ..., virtualKey: 0, keyDown: true)` + `CGEventKeyboardSetUnicodeString` (supports English, Chinese, Khmer, emoji without touching `NSPasteboard`) |
| **DPI-Safe Mouse Executor** | `SendInput(MOUSEEVENTF_MOVE \| MOUSEEVENTF_ABSOLUTE \| MOUSEEVENTF_VIRTUALDESK)` | `CGEvent(mouseEventSource: ..., mouseType: .mouseMoved / .leftMouseDown / .leftMouseUp, mouseCursorPosition: CGPoint)` in global display points (AppKit/Quartz uses logical points directly) |
| **Targeting Ring Overlay** | Secondary transparent DX11 + Direct2D click-through overlay | Secondary borderless `NSPanel` (`ignoresMouseEvents = true`, `sharingType = .none`) with a `CAShapeLayer` / CoreGraphics glowing cyan ring + pill |

---

## 3. Recommended Objective-C++ Bridge Pattern (`apps/macos/`)

1. Keep `apps/macos/CMakeLists.txt` linking `ghostcore::ai` (`target_link_libraries(GhostCoreMac PRIVATE ghostcore::ai)`).
2. Create a thin Objective-C++ wrapper (`GhostCoreBridge.h` / `GhostCoreBridge.mm`) exposing C++/ObjC methods (`streamChat:`, `planNextStep:`, `synthesizeTts:`, `armUtf8:`, `triggerAbort`) to SwiftUI/AppKit.
3. Reuse `web_ui/dist` verbatim by swapping the JS bridge transport in `web_ui/src/bridge.ts`:
   - Windows: `window.chrome.webview.postMessage(...)`
   - macOS: `window.webkit.messageHandlers.ghostcore.postMessage(...)`
4. Enable Metal for `whisper.cpp` on Apple Silicon by setting `GGML_METAL=ON` in `apps/macos/CMakeLists.txt`.
