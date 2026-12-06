<div align="center">
  <img src="docs/assets/ghostcore-logo.svg" alt="GhostCore Logo" width="128" height="128" />
  <h1>GhostCore</h1>
  <p><strong>Native C++20 Floating AI HUD for Windows (with a Cross-Platform Core Ready for macOS)</strong></p>

  <p>
    <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++20" />
    <img src="https://img.shields.io/badge/Platform-Windows%20x64-0078D6?style=for-the-badge&logo=windows&logoColor=white" alt="Windows x64" />
    <img src="https://img.shields.io/badge/License-MIT-4EDEA3?style=for-the-badge" alt="MIT License" />
    <img src="https://img.shields.io/badge/BYOK-Bring%20Your%20Own%20Key-22D3EE?style=for-the-badge" alt="Bring Your Own Key" />
  </p>
</div>

---

## What Is GhostCore?

**GhostCore** is an open-source, ultra-lightweight (`~1.86 MB` binary) native **C++20 floating AI assistant** built for developers, researchers, and power users who want instant AI help without breaking their workflow.

It is **100% Bring-Your-Own-Key (BYOK)** — zero hardcoded keys, zero subscriptions, and zero telemetry. Add your own API keys in Settings (encrypted locally on your machine with Windows DPAPI) or run completely offline at **$0** with **Local Ollama**, **whisper.cpp**, and a local TTS server.

### Key Capabilities
- **Stealth Non-Activating Frosted HUD:** Dark frosted glass overlay (`#14161B`) with `WS_EX_NOACTIVATE`, adjustable opacity (`30%–100%`), capture protection (`WDA_EXCLUDEFROMCAPTURE`), click-through Ghost Mode (`WS_EX_TRANSPARENT`), and a graceful single-process **Dear ImGui** fallback.
- **Multi-AI Failover Router (`libs/ghostcore_ai`):** Pre-seeded with **Google AI Studio**, **OpenRouter Free**, **DeepSeek / Qwen**, and **Local Ollama**. Automatically fails over on HTTP `429`, `402`, `5xx`, or timeouts with a live amber failover banner.
- **GPU-Speed Screen Vision:** Captures your active monitor via DXGI Desktop Duplication (or drag-crop region overlay), resizes & JPEG-encodes strictly in RAM (zero temp files), and routes directly to vision-capable models.
- **Embedded Web Workspace:** Built-in Edge WebView2 tabs for **ChatGPT**, **Gemini**, **Claude**, or any custom URL, with 1-click **Arm Selection**.
- **Silent Clipboard Chips & Clipboard-Free "Arm & Type":** Optional clipboard listener with 1-click *Explain / Translate / Fix Code / Short Reply* chips, plus private in-RAM `SendInput(KEYEVENTF_UNICODE)` typing (English, Chinese, Khmer, emoji) without touching the Windows clipboard.
- **Vision-to-Click Screen Agent:** Structured JSON action planner with glowing DX11 targeting ring, **Preview & Confirm** vs. **Auto-Click Loop (5x)**, risky-verb guardrails (`Submit`, `Delete`, `Pay`, `Confirm`, `Send`), and an unconditional **Global Kill Switch (`Ctrl+Shift+X`)**.
- **Offline Live Audio & Local `$0` TTS:** Windows WASAPI loopback capture + `whisper.cpp` (16 kHz mono + RMS VAD) for **Summarize Last 2 Min** and **Suggest Reply**, plus optional local `/v1/audio/speech` WAV playback.

---

## Tech Stack

### Native Core & Windows Engine
<p>
  <img src="https://img.shields.io/badge/C%2B%2B20-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/CMake-064F8C?style=flat-square&logo=cmake&logoColor=white" alt="CMake" />
  <img src="https://img.shields.io/badge/vcpkg-5C2D91?style=flat-square&logo=microsoft&logoColor=white" alt="vcpkg" />
  <img src="https://img.shields.io/badge/DirectX%2011%20%2B%20Direct2D-107C10?style=flat-square&logo=xbox&logoColor=white" alt="DirectX 11" />
  <img src="https://img.shields.io/badge/Edge%20WebView2-0078D7?style=flat-square&logo=microsoftedge&logoColor=white" alt="Edge WebView2" />
  <img src="https://img.shields.io/badge/Dear%20ImGui-1F2937?style=flat-square&logo=opengl&logoColor=white" alt="Dear ImGui" />
  <img src="https://img.shields.io/badge/libcurl-073551?style=flat-square&logo=curl&logoColor=white" alt="libcurl" />
  <img src="https://img.shields.io/badge/whisper.cpp-111827?style=flat-square&logo=openai&logoColor=white" alt="whisper.cpp" />
  <img src="https://img.shields.io/badge/Catch2-0F766E?style=flat-square&logo=checkmarx&logoColor=white" alt="Catch2" />
</p>

### Embedded Stitch HUD (`web_ui/`)
<p>
  <img src="https://img.shields.io/badge/React%2018-20232A?style=flat-square&logo=react&logoColor=61DAFB" alt="React 18" />
  <img src="https://img.shields.io/badge/TypeScript-3178C6?style=flat-square&logo=typescript&logoColor=white" alt="TypeScript" />
  <img src="https://img.shields.io/badge/Tailwind%20CSS-06B6D4?style=flat-square&logo=tailwindcss&logoColor=white" alt="Tailwind CSS" />
  <img src="https://img.shields.io/badge/Vite-646CFF?style=flat-square&logo=vite&logoColor=white" alt="Vite" />
</p>

---

## Architecture

```mermaid
flowchart TB
    subgraph Core["libs/ghostcore_ai (Pure C++20 — Zero Win32 Headers)"]
        Provider["provider.hpp\nProviderConfig · ChatMessage · Presets"]
        Router["sse_router.hpp/.cpp\nlibcurl SSE Streaming · Auto-Failover"]
        Agent["screen_agent.hpp/.cpp\nVision-to-Click Planner · DPI Coord Math · Kill Switch"]
        Enc["encoding.hpp/.cpp\nIn-RAM Base64 · UTF-8→UTF-16 Normalizer"]
        Tts["tts_client.hpp/.cpp\nLocal $0 /v1/audio/speech Client"]
        State["hud_state.hpp/.cpp\nShared HUD State & JSON"]
    end

    subgraph Win["apps/windows (Win32 + DX11 + Edge WebView2 + WASAPI)"]
        Overlay["overlay_window + target_ring_overlay\nWS_EX_NOACTIVATE · WDA_EXCLUDEFROMCAPTURE"]
        WebView["webview_host + web_ui/dist\nReact/Tailwind HUD + Web Workspace"]
        ImGui["dx11_renderer + hud_imgui\nSingle-Process DX11 Fallback HUD"]
        Vault["dpapi_vault + logger\nCryptProtectData · Redacting Logs · Crash Filter"]
        Capture["dxgi_capture · region_overlay · clipboard_watch\naudio_loopback (WASAPI) · whisper_engine"]
        Input["raw_hotkeys · armed_typer · mouse_agent\nRIDEV_INPUTSINK · SendInput · DesktopWatchdog"]
    end

    subgraph Mac["apps/macos (Planned — see docs/macos-handoff.md)"]
        MacUI["NSPanel · WKWebView · ScreenCaptureKit\nCoreAudio · Keychain · CGEvent"]
    end

    Win --> Core
    Mac -.-> Core
```

---

## Global Hotkey Cheatsheet

| Hotkey | Action |
| :--- | :--- |
| `Ctrl+Shift+H` | Toggle Capture Shield (`WDA_EXCLUDEFROMCAPTURE` vs `WDA_NONE`) |
| `Ctrl+Shift+I` | Toggle Click-Through / Ghost Mode (also toggleable from System Tray) |
| `Ctrl+Shift+M` | Show / Hide HUD |
| `Ctrl+Shift+Space` | Toggle Quick-Type Mode (`Enter` / `Esc` restores focus to previous app) |
| `Ctrl+Shift+S` | Capture active monitor via DXGI Desktop Duplication → Vision AI |
| `Ctrl+Shift+A` | Translucent, capture-protected region-crop drag → Vision AI |
| `Ctrl+Shift+V` | Replay Armed Text via `SendInput(KEYEVENTF_UNICODE)` (clipboard-free) |
| `Ctrl+Shift+X` | **Global Kill Switch** — aborts AI streams, typing, TTS, and Screen Agent |
| `Ctrl+Shift+Q` | Clean exit (<250ms teardown) |

---

## Build & Run (Windows x64)

### Prerequisites
- **CMake 3.24+**, **Visual Studio 2022 Build Tools** (`Desktop development with C++`), **vcpkg** (`VCPKG_ROOT` set), and **Node.js 20+**.

```powershell
# 1. Build the embedded React/Tailwind UI
cd web_ui; npm install; npm run build; cd ..

# 2. Configure & build Release x64
cmake --preset x64-release
cmake --build --preset x64-release --config Release

# 3. Run the Catch2 unit test suite (13 tests)
ctest --preset x64-release --output-on-failure

# 4. Create the portable dist/GhostCore-win64.zip bundle
.\scripts\package-windows.ps1
```

### Local `$0` AI Setup (Optional)
1. **Offline Live Audio (`whisper.cpp`):** Download `ggml-base.en.bin` (~148 MB) from Hugging Face (`ggerganov/whisper.cpp`) and place it in `%APPDATA%\GhostCore\models\ggml-base.en.bin`.
2. **Local LLM (`Ollama`):** Run `ollama pull qwen2.5:7b` and `ollama serve` (already pre-seeded as provider #4).
3. **Local Voice-Cloning TTS:** Run any local OpenAI-compatible `/v1/audio/speech` server on `http://localhost:8000/v1/audio/speech` (Qwen3-TTS, Fun-CosyVoice 3, or Chatterbox) and toggle **TTS**.

---

## How to Extend & Contribute (Take This Project Further)

GhostCore is cleanly separated so contributors can extend the AI core, the React UI, or port it to macOS without fighting tangled code:

```text
GhostCore/
├── libs/ghostcore_ai/     # Pure cross-platform C++20 static library (NO <windows.h>)
│   ├── include/           # Public headers (provider, sse_router, screen_agent, encoding, tts_client)
│   ├── src/               # Implementations
│   └── tests/             # Offline Catch2 unit tests (mock IHttpTransport)
├── apps/windows/          # Windows native shell (Win32, DX11, WebView2, WASAPI, DPAPI)
│   └── src/
│       ├── capture/       # dxgi_capture, region_overlay, clipboard_watch, audio_loopback, whisper_engine
│       ├── core/          # overlay_window, raw_hotkeys, tray_icon, dpapi_vault, ai_worker, agent_controller, desktop_bridge, logger
│       ├── input/         # armed_typer, mouse_agent
│       └── ui/            # dx11_renderer, hud_imgui, target_ring_overlay, webview_host
├── web_ui/                # React + TypeScript + Tailwind CSS UI bundled into web_ui/dist/
├── scripts/               # package-windows.ps1 portable release builder
└── docs/                  # macos-handoff.md & brand assets
```

### Common Extension Recipes
1. **Add a New AI Provider or Preset:**
   - Edit `default_providers()` or `default_presets()` in [provider.hpp](libs/ghostcore_ai/include/ghostcore_ai/provider.hpp) — any OpenAI-compatible `/chat/completions` endpoint works out of the box.
2. **Add a New Feature Between UI and C++:**
   - Add the typed message to `UiToHostMessage` / `HostToUiMessage` in [web_ui/src/bridge.ts](web_ui/src/bridge.ts).
   - Handle the `type` string inside `webViewHost.initialize(...)` in [apps/windows/src/main.cpp](apps/windows/src/main.cpp).
   - Rebuild with `.\scripts\package-windows.ps1`.
3. **Add Unit Tests for Core Logic:**
   - Keep new platform-independent logic inside `libs/ghostcore_ai/` and add a Catch2 test file in `libs/ghostcore_ai/tests/` (register it in `libs/ghostcore_ai/CMakeLists.txt`). Run `ctest --preset x64-release --output-on-failure`.
4. **Build the macOS App (`apps/macos/`):**
   - Follow [docs/macos-handoff.md](docs/macos-handoff.md) to link `ghostcore::ai` into a native `NSPanel` + `WKWebView` + `ScreenCaptureKit` + `CoreAudio` macOS app reusing `web_ui/dist` verbatim.

### Contributing
1. Fork the repository and create a feature branch (`git checkout -b feat/your-feature`).
2. Keep `libs/ghostcore_ai/` 100% free of `<windows.h>` / OS-specific includes.
3. Ensure `cmake --build --preset x64-release --config Release` builds with **0 warnings** and `ctest --preset x64-release --output-on-failure` passes **100%**.
4. Open a Pull Request!

## License

MIT License — see [LICENSE](LICENSE).
