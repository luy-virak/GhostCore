import React, { useEffect, useRef, useState } from 'react';
import {
  Camera,
  Check,
  Copy,
  Crop,
  Eye,
  EyeOff,
  Ghost,
  GripHorizontal,
  Headphones,
  HelpCircle,
  Keyboard,
  Send,
  Square,
  Volume2,
  X,
  Zap,
  AlertTriangle,
} from 'lucide-react';
import {
  HostStatePayload,
  ProviderTestResult,
  postToHost,
  subscribeHost,
} from './bridge';
import { MarkdownCard } from './components/MarkdownCard';
import { SettingsView } from './components/SettingsView';
import { AgentView } from './components/AgentView';
import { WebWorkspaceView } from './components/WebWorkspaceView';
import { HelpView } from './components/HelpView';

type MainTab = 'hud' | 'web' | 'agent' | 'settings' | 'help';

const DEFAULT_STATE: HostStatePayload = {
  visible: true,
  captureProtected: true,
  clickThrough: false,
  quickTypeMode: false,
  opacity: 0.9,
  testClickCount: 0,
  watchClipboard: false,
  typingCadenceMs: 40,
  followDesktopWatchdog: false,
  isStreaming: false,
  isTestingChain: false,
  isTypingArmed: false,
  armedCharCount: 0,
  activeProvider: '',
  captureStatus: '',
  clipboardCandidate: '',
  providers: [
    {
      id: 'google-ai-studio',
      name: 'Google AI Studio',
      base_url: 'https://generativelanguage.googleapis.com/v1beta/openai',
      api_key: '',
      model: 'gemini-3.8-flash',
      supports_vision: true,
      enabled: true,
      is_local: false,
      timeout_ms: 12000,
    },
    {
      id: 'openrouter-free',
      name: 'OpenRouter Free',
      base_url: 'https://openrouter.ai/api/v1',
      api_key: '',
      model: 'openrouter/free',
      supports_vision: true,
      enabled: true,
      is_local: false,
      timeout_ms: 12000,
    },
    {
      id: 'deepseek-qwen',
      name: 'DeepSeek / Qwen',
      base_url: 'https://api.deepseek.com/v1',
      api_key: '',
      model: 'deepseek-chat',
      supports_vision: false,
      enabled: true,
      is_local: false,
      timeout_ms: 12000,
    },
    {
      id: 'local-ollama',
      name: 'Local Ollama',
      base_url: 'http://localhost:11434/v1',
      api_key: 'ollama',
      model: 'qwen2.5:7b',
      supports_vision: false,
      enabled: true,
      is_local: true,
      timeout_ms: 12000,
    },
  ],
  presets: [
    { id: 'debug', label: 'Debug', system_prompt: '', user_prefix: '' },
    { id: 'meeting', label: 'Meeting', system_prompt: '', user_prefix: '' },
    { id: 'translate', label: 'Translate', system_prompt: '', user_prefix: '' },
  ],
  agent: {
    running: false,
    waitingForApproval: false,
    statusText: 'Idle',
    pendingAction: {
      action: 'invalid',
      x_norm: 500,
      y_norm: 500,
      text: '',
      label: '',
      intent: '',
      confidence: 0,
      is_risky: false,
    },
    stepLog: [],
  },
  activeWebTab: '',
  audioActive: false,
  audioStatus: 'Audio Off',
  ttsEnabled: false,
};

export const App: React.FC = () => {
  const [host, setHost] = useState<HostStatePayload>(DEFAULT_STATE);
  const [tab, setTab] = useState<MainTab>('hud');
  const [selectedPresetId, setSelectedPresetId] = useState<string>('debug');
  const [promptInput, setPromptInput] = useState('');
  const [answerText, setAnswerText] = useState('');
  const [failoverBanner, setFailoverBanner] = useState('');
  const [errorBanner, setErrorBanner] = useState('');
  const [testResults, setTestResults] = useState<
    Record<string, ProviderTestResult>
  >({});
  const [copiedAll, setCopiedAll] = useState(false);
  const [armedAll, setArmedAll] = useState(false);

  const inputRef = useRef<HTMLInputElement>(null);
  const answerScrollRef = useRef<HTMLDivElement>(null);
  const draggingRef = useRef(false);

  useEffect(() => {
    const unsub = subscribeHost((msg) => {
      switch (msg.type) {
        case 'state_sync':
          setHost(msg.payload);
          break;
        case 'stream_start':
          setAnswerText('');
          setFailoverBanner('');
          setErrorBanner('');
          break;
        case 'stream_token':
          setAnswerText((prev) => prev + msg.token);
          break;
        case 'stream_provider':
          setHost((prev) => ({ ...prev, activeProvider: msg.provider_name }));
          break;
        case 'stream_failover':
          setFailoverBanner(
            `Auto-Failover: ${msg.from} → ${msg.to} (${
              msg.status_code > 0 ? `HTTP ${msg.status_code}` : 'timeout'
            })`,
          );
          break;
        case 'stream_error':
          setErrorBanner(msg.message);
          break;
        case 'provider_test':
          setTestResults((prev) => ({
            ...prev,
            [msg.result.provider_id]: msg.result,
          }));
          break;
        case 'quick_type_focus':
          setTab('hud');
          setTimeout(() => inputRef.current?.focus(), 10);
          break;
        default:
          break;
      }
    });

    postToHost({ type: 'ui_ready' });
    return unsub;
  }, []);

  // Automatically enable typing focus when clicking text inputs (Settings API keys,
  // Agent goal, prompt box) and restore WS_EX_NOACTIVATE when leaving them.
  useEffect(() => {
    const isTextInput = (el: EventTarget | null): boolean => {
      if (!(el instanceof HTMLElement)) return false;
      if (el.tagName === 'TEXTAREA') return true;
      if (el.tagName === 'INPUT') {
        const type = (el as HTMLInputElement).type;
        return type !== 'checkbox' && type !== 'range' && type !== 'button' && type !== 'radio';
      }
      return false;
    };

    const onMouseDown = (ev: MouseEvent) => {
      if (isTextInput(ev.target)) {
        postToHost({ type: 'enter_quick_type' });
      }
    };

    const onFocusOut = (ev: FocusEvent) => {
      if (isTextInput(ev.target) && !isTextInput(ev.relatedTarget)) {
        // Defer slightly so clicking another input in Settings doesn't drop focus.
        setTimeout(() => {
          if (!isTextInput(document.activeElement)) {
            postToHost({ type: 'exit_quick_type' });
          }
        }, 50);
      }
    };

    const onMouseUp = () => {
      if (draggingRef.current) {
        draggingRef.current = false;
        postToHost({ type: 'end_drag' });
      }
    };

    document.addEventListener('mousedown', onMouseDown, true);
    document.addEventListener('focusout', onFocusOut, true);
    window.addEventListener('mouseup', onMouseUp, true);
    return () => {
      document.removeEventListener('mousedown', onMouseDown, true);
      document.removeEventListener('focusout', onFocusOut, true);
      window.removeEventListener('mouseup', onMouseUp, true);
    };
  }, []);

  const handleSurfacePointerDown = (e: React.PointerEvent<HTMLDivElement>) => {
    if (e.button !== 0) return;
    const target = e.target as HTMLElement | null;
    if (
      target?.closest(
        'button, input, textarea, select, a, label, [data-no-drag="true"]',
      )
    ) {
      return;
    }
    e.preventDefault();
    draggingRef.current = true;
    try {
      e.currentTarget.setPointerCapture(e.pointerId);
    } catch {
      // Ignore if pointer capture is unavailable.
    }
    postToHost({ type: 'begin_drag' });
  };

  const handleSurfacePointerMove = () => {
    if (!draggingRef.current) return;
    postToHost({ type: 'drag_move' });
  };

  const handleSurfacePointerUp = (e: React.PointerEvent<HTMLDivElement>) => {
    if (!draggingRef.current) return;
    draggingRef.current = false;
    try {
      e.currentTarget.releasePointerCapture(e.pointerId);
    } catch {
      // Ignore.
    }
    postToHost({ type: 'end_drag' });
  };

  useEffect(() => {
    const el = answerScrollRef.current;
    if (el) {
      el.scrollTop = el.scrollHeight;
    }
  }, [answerText]);

  const handleSubmitPrompt = (e?: React.FormEvent) => {
    e?.preventDefault();
    const trimmed = promptInput.trim();
    if (!trimmed) return;
    setPromptInput('');
    setAnswerText('');
    setFailoverBanner('');
    setErrorBanner('');
    postToHost({
      type: 'submit_prompt',
      prompt: trimmed,
      preset_id: selectedPresetId,
    });
    if (host.quickTypeMode) {
      postToHost({ type: 'exit_quick_type' });
    }
  };

  const runClipboardAction = (sysPrompt: string, prefix: string) => {
    const text = host.clipboardCandidate;
    if (!text) return;
    setAnswerText('');
    setFailoverBanner('');
    setErrorBanner('');
    postToHost({
      type: 'submit_custom_messages',
      system_prompt: sysPrompt,
      user_prompt: `${prefix}\n\n${text}`,
    });
    postToHost({ type: 'dismiss_clipboard' });
  };

  return (
    <div className="w-full h-full p-1 bg-transparent flex items-stretch justify-center">
      <div
        onPointerDown={handleSurfacePointerDown}
        onPointerMove={handleSurfacePointerMove}
        onPointerUp={handleSurfacePointerUp}
        onPointerCancel={handleSurfacePointerUp}
        className="w-full max-w-[440px] h-full rounded-[14px] border border-white/15 shadow-2xl flex flex-col overflow-hidden backdrop-blur-xl"
        style={{
          backgroundColor: `rgba(20, 22, 27, ${Math.min(1, Math.max(0.3, host.opacity))})`,
        }}
      >
        {/* Top Frameless Drag Bar + Mode Tabs */}
        <div className="flex items-center justify-between px-3 pt-2.5 pb-2 border-b border-white/10 cursor-move">
          <div className="flex items-center gap-2 flex-1 min-w-0">
            <span className="w-2.5 h-2.5 rounded-full bg-accent-cyan shadow-[0_0_8px_#22D3EE]" />
            <span className="text-xs font-semibold tracking-tight text-text-primary">
              GhostCore
            </span>
            <GripHorizontal className="w-3.5 h-3.5 text-text-secondary/60 ml-1" />
          </div>

          <div className="flex items-center gap-1">
            {(['hud', 'web', 'agent', 'settings'] as MainTab[]).map((t) => (
              <button
                key={t}
                type="button"
                onClick={() => {
                  setTab(t);
                  if (t !== 'web' && host.activeWebTab) {
                    postToHost({ type: 'web_workspace_close' });
                  }
                }}
                className={`px-2 py-0.5 rounded text-[11px] font-medium capitalize transition ${
                  tab === t
                    ? 'bg-surface-pill text-text-primary border border-white/15'
                    : 'text-text-secondary hover:text-text-primary'
                }`}
              >
                {t}
              </button>
            ))}
            <button
              type="button"
              onClick={() => postToHost({ type: 'hide_hud' })}
              className="p-1 rounded text-text-secondary hover:text-text-primary hover:bg-white/10 ml-0.5"
              title="Hide HUD (Ctrl+Shift+M)"
            >
              <X className="w-3.5 h-3.5" />
            </button>
          </div>
        </div>

        {/* Live Status Pills Bar */}
        <div className="flex items-center gap-1.5 px-3 py-2 border-b border-white/5 flex-wrap">
          <button
            type="button"
            onClick={() => postToHost({ type: 'toggle_capture_shield' })}
            className={`inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10.5px] font-semibold ${
              host.captureProtected
                ? 'bg-status-hidden text-on-status-hidden'
                : 'bg-status-amber text-on-status-amber'
            }`}
          >
            {host.captureProtected ? (
              <EyeOff className="w-3 h-3" />
            ) : (
              <Eye className="w-3 h-3" />
            )}
            {host.captureProtected ? 'Hidden' : 'Visible'}
          </button>

          <button
            type="button"
            onClick={() => postToHost({ type: 'toggle_quick_type' })}
            className={`inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10.5px] font-semibold ${
              host.quickTypeMode
                ? 'bg-accent-purple/25 text-accent-purple'
                : 'bg-status-nofocus text-on-status-nofocus'
            }`}
          >
            <Keyboard className="w-3 h-3" />
            {host.quickTypeMode ? 'Typing' : 'No-Focus'}
          </button>

          <button
            type="button"
            onClick={() => postToHost({ type: 'toggle_click_through' })}
            title="Ghost Click-Through Mode (Press Ctrl+Shift+I or use Tray Menu to exit)"
            className={`inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10.5px] font-semibold ${
              host.clickThrough
                ? 'bg-status-cyan text-on-status-cyan'
                : 'bg-surface-pill text-text-secondary'
            }`}
          >
            <Ghost className="w-3 h-3" />
            Ghost
          </button>

          <button
            type="button"
            onClick={() => {
              setTab(tab === 'help' ? 'hud' : 'help');
              if (host.activeWebTab) {
                postToHost({ type: 'web_workspace_close' });
              }
            }}
            className={`inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10.5px] font-semibold transition ${
              tab === 'help'
                ? 'bg-accent-sparkle/25 text-accent-sparkle'
                : 'bg-surface-pill text-text-secondary hover:text-text-primary'
            }`}
            title="Learn all GhostCore functions & shortcuts"
          >
            <HelpCircle className="w-3 h-3" />
            How to use it
          </button>

          <div className="flex-1" />

          <button
            type="button"
            onClick={() => postToHost({ type: 'capture_full_screen' })}
            className="p-1 rounded bg-surface-pill text-text-secondary hover:text-accent-cyan"
            title="Capture Active Monitor (Ctrl+Shift+S)"
          >
            <Camera className="w-3.5 h-3.5" />
          </button>
          <button
            type="button"
            onClick={() => postToHost({ type: 'capture_region' })}
            className="p-1 rounded bg-surface-pill text-text-secondary hover:text-accent-cyan"
            title="Region Crop Capture (Ctrl+Shift+A)"
          >
            <Crop className="w-3.5 h-3.5" />
          </button>
          <button
            type="button"
            onClick={() => postToHost({ type: 'test_click' })}
            className="px-2 py-0.5 rounded bg-surface-pill text-[10.5px] font-mono text-text-secondary hover:text-text-primary"
            title="Verify zero window.blur in Chrome"
          >
            Clicks:{host.testClickCount}
          </button>
        </div>

        {/* Ghost Mode Exit Banner */}
        {host.clickThrough && (
          <div className="px-3 py-1 bg-status-cyan/80 border-b border-accent-cyan/40 text-[10.5px] text-on-status-cyan text-center font-medium">
            Ghost Click-Through Active — Press <kbd className="px-1 rounded bg-glass-surface/60">Ctrl+Shift+I</kbd> or right-click Tray Icon to interact
          </div>
        )}

        {/* Main Content View */}
        <div className="flex-1 min-h-0 px-3 py-2.5 flex flex-col gap-2 overflow-hidden">
          {tab === 'help' && (
            <HelpView
              onBack={() => setTab('hud')}
              onOpenSettings={() => setTab('settings')}
            />
          )}

          {tab === 'settings' && (
            <SettingsView
              providers={host.providers}
              opacity={host.opacity}
              typingCadenceMs={host.typingCadenceMs}
              watchClipboard={host.watchClipboard}
              followDesktopWatchdog={host.followDesktopWatchdog}
              isTestingChain={host.isTestingChain}
              testResults={testResults}
              onOpacityChange={(val) => {
                setHost((prev) => ({ ...prev, opacity: val }));
                postToHost({ type: 'set_opacity', opacity: val });
              }}
              onSave={(providers, typingCadenceMs, watchClipboard, watchdog) =>
                postToHost({
                  type: 'save_config',
                  providers,
                  opacity: host.opacity,
                  typing_cadence_ms: typingCadenceMs,
                  watch_clipboard: watchClipboard,
                  follow_desktop_watchdog: watchdog,
                })
              }
              onTestChain={(providers) => {
                setTestResults({});
                postToHost({ type: 'test_failover_chain', providers });
              }}
              onSwitchToImGui={() => postToHost({ type: 'switch_to_imgui' })}
            />
          )}

          {tab === 'agent' && (
            <AgentView
              agent={host.agent}
              onStart={(goal, guardrails) =>
                postToHost({ type: 'start_agent', goal, guardrails })
              }
              onApprove={() => postToHost({ type: 'approve_agent' })}
              onSkip={() => postToHost({ type: 'skip_agent' })}
              onAbort={() => postToHost({ type: 'abort_agent' })}
            />
          )}

          {tab === 'web' && (
            <WebWorkspaceView
              activeTab={host.activeWebTab}
              onOpenTab={(tabId, url) =>
                postToHost({ type: 'web_workspace_open', tab: tabId, url })
              }
              onCloseWorkspace={() =>
                postToHost({ type: 'web_workspace_close' })
              }
              onArmSelection={() =>
                postToHost({ type: 'web_workspace_arm_selection' })
              }
            />
          )}

          {tab === 'hud' && (
            <>
              {/* Preset Chips + Live Audio & TTS */}
              <div className="flex items-center gap-1.5 flex-wrap">
                {host.presets.map((preset) => (
                  <button
                    key={preset.id}
                    type="button"
                    onClick={() => setSelectedPresetId(preset.id)}
                    className={`px-2.5 py-0.5 rounded-full text-[11px] font-medium transition ${
                      selectedPresetId === preset.id
                        ? 'bg-status-cyan text-on-status-cyan border border-accent-cyan/40'
                        : 'bg-surface-pill text-text-secondary hover:text-text-primary'
                    }`}
                  >
                    {preset.label}
                  </button>
                ))}
                <div className="flex-1" />
                <button
                  type="button"
                  onClick={() => postToHost({ type: 'toggle_live_audio' })}
                  className={`inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10.5px] font-medium ${
                    host.audioActive
                      ? 'bg-status-hidden text-on-status-hidden'
                      : 'bg-surface-pill text-text-secondary hover:text-text-primary'
                  }`}
                  title={host.audioStatus}
                >
                  <Headphones className="w-3 h-3" />
                  {host.audioActive ? 'Live Audio' : 'Audio'}
                </button>
                <button
                  type="button"
                  onClick={() =>
                    postToHost({ type: 'toggle_tts', enabled: !host.ttsEnabled })
                  }
                  className={`inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10.5px] font-medium ${
                    host.ttsEnabled
                      ? 'bg-accent-purple/25 text-accent-purple'
                      : 'bg-surface-pill text-text-secondary hover:text-text-primary'
                  }`}
                  title="Speak Answers via local $0 TTS server"
                >
                  <Volume2 className="w-3 h-3" />
                  TTS
                </button>
                {host.armedCharCount > 0 && (
                  <span className="text-[10.5px] font-mono text-on-status-hidden">
                    Armed:{host.armedCharCount} (^V)
                  </span>
                )}
              </div>

              {/* Offline Live Audio Transcript Actions */}
              {host.audioActive && (
                <div className="rounded-md bg-status-hidden/35 border border-on-status-hidden/30 px-2.5 py-1.5 flex items-center justify-between gap-2">
                  <span className="text-[10.5px] text-on-status-hidden truncate">
                    {host.audioStatus}
                  </span>
                  <div className="flex items-center gap-1.5 shrink-0">
                    <button
                      type="button"
                      onClick={() => postToHost({ type: 'summarize_last_2min' })}
                      className="px-2 py-0.5 rounded bg-surface-pill text-[10px] text-text-primary hover:bg-white/15"
                    >
                      Summarize Last 2 Min
                    </button>
                    <button
                      type="button"
                      onClick={() => postToHost({ type: 'suggest_audio_reply' })}
                      className="px-2 py-0.5 rounded bg-status-cyan text-[10px] text-on-status-cyan hover:brightness-110"
                    >
                      Suggest Reply
                    </button>
                  </div>
                </div>
              )}

              {/* Silent Clipboard Action Chip Bar */}
              {host.clipboardCandidate && (
                <div className="rounded-md bg-status-nofocus/50 border border-accent-sparkle/40 p-2 space-y-1.5">
                  <div className="flex items-center justify-between text-[10.5px] text-on-status-nofocus">
                    <span className="truncate">
                      Clipboard: {host.clipboardCandidate.slice(0, 48)}
                    </span>
                    <button
                      type="button"
                      onClick={() => postToHost({ type: 'dismiss_clipboard' })}
                    >
                      <X className="w-3 h-3" />
                    </button>
                  </div>
                  <div className="flex items-center gap-1.5 flex-wrap">
                    {[
                      {
                        label: 'Explain',
                        sys: 'Explain clearly and concisely.',
                        pre: 'Explain this:',
                      },
                      {
                        label: 'Translate',
                        sys: 'Translate naturally into clear English.',
                        pre: 'Translate this:',
                      },
                      {
                        label: 'Fix Code',
                        sys: 'Find bugs and return minimal fixed code.',
                        pre: 'Fix this code:',
                      },
                      {
                        label: 'Short Reply',
                        sys: 'Write a concise, natural professional reply.',
                        pre: 'Write a short reply to:',
                      },
                    ].map((chip) => (
                      <button
                        key={chip.label}
                        type="button"
                        onClick={() => runClipboardAction(chip.sys, chip.pre)}
                        className="px-2 py-0.5 rounded bg-surface-pill text-[10.5px] text-text-primary hover:bg-white/15"
                      >
                        {chip.label}
                      </button>
                    ))}
                  </div>
                </div>
              )}

              {/* Amber Auto-Failover Banner */}
              {failoverBanner && (
                <div className="rounded-md bg-status-amber border border-on-status-amber/60 px-2.5 py-1.5 flex items-center justify-between text-[11px] text-on-status-amber">
                  <span className="flex items-center gap-1.5 truncate">
                    <AlertTriangle className="w-3.5 h-3.5 shrink-0" />
                    {failoverBanner}
                  </span>
                  <button type="button" onClick={() => setFailoverBanner('')}>
                    <X className="w-3 h-3" />
                  </button>
                </div>
              )}

              {errorBanner && (
                <div className="rounded-md bg-status-danger border border-on-status-danger/50 px-2.5 py-1.5 text-[11px] text-on-status-danger truncate">
                  {errorBanner}
                </div>
              )}

              {/* Streamed Answer Card */}
              <div className="flex-1 min-h-0 rounded-md bg-surface-elevated border border-white/10 flex flex-col overflow-hidden">
                <div className="flex items-center justify-between px-2.5 py-1.5 border-b border-white/10">
                  <span className="text-[11px] font-medium text-on-status-hidden truncate">
                    {host.activeProvider
                      ? `${host.activeProvider}${host.isStreaming ? ' · streaming...' : ''}`
                      : host.captureStatus || 'Streamed AI Card'}
                  </span>
                  <div className="flex items-center gap-1.5">
                    {host.isStreaming && (
                      <button
                        type="button"
                        onClick={() => postToHost({ type: 'cancel_stream' })}
                        className="inline-flex items-center gap-1 px-1.5 py-0.5 rounded bg-status-danger text-on-status-danger text-[10px]"
                      >
                        <Square className="w-2.5 h-2.5" /> Stop
                      </button>
                    )}
                    <button
                      type="button"
                      disabled={!answerText}
                      onClick={() => {
                        postToHost({ type: 'arm_text', text: answerText });
                        setArmedAll(true);
                        setTimeout(() => setArmedAll(false), 1200);
                      }}
                      className="inline-flex items-center gap-1 px-2 py-0.5 rounded bg-status-cyan/80 text-on-status-cyan text-[10px] hover:bg-status-cyan disabled:opacity-40"
                    >
                      <Zap className="w-2.5 h-2.5" />
                      {armedAll ? 'Armed!' : 'Arm Text'}
                    </button>
                    <button
                      type="button"
                      disabled={!answerText}
                      onClick={() => {
                        postToHost({ type: 'copy_text', text: answerText });
                        setCopiedAll(true);
                        setTimeout(() => setCopiedAll(false), 1200);
                      }}
                      className="inline-flex items-center gap-1 px-2 py-0.5 rounded bg-surface-pill text-text-primary text-[10px] hover:bg-white/15 disabled:opacity-40"
                    >
                      {copiedAll ? (
                        <Check className="w-2.5 h-2.5 text-on-status-hidden" />
                      ) : (
                        <Copy className="w-2.5 h-2.5" />
                      )}
                      {copiedAll ? 'Copied' : 'Copy'}
                    </button>
                  </div>
                </div>
                <div
                  ref={answerScrollRef}
                  data-no-drag="true"
                  className="flex-1 overflow-y-auto p-2.5"
                >
                  <MarkdownCard
                    content={answerText}
                    onCopy={(t) => postToHost({ type: 'copy_text', text: t })}
                    onArm={(t) => postToHost({ type: 'arm_text', text: t })}
                  />
                </div>
              </div>

              {/* Quick-Type Input Bar */}
              <form onSubmit={handleSubmitPrompt} className="flex gap-1.5">
                <input
                  ref={inputRef}
                  value={promptInput}
                  onChange={(e) => setPromptInput(e.target.value)}
                  onKeyDown={(e) => {
                    if (e.key === 'Escape' && host.quickTypeMode) {
                      postToHost({ type: 'exit_quick_type' });
                    }
                  }}
                  placeholder={
                    host.quickTypeMode
                      ? 'Ask GhostCore... (Enter to send, Esc to release)'
                      : 'Press Ctrl+Shift+Space to Quick-Type...'
                  }
                  className="flex-1 px-2.5 py-1.5 rounded-md bg-surface-code border border-white/10 text-xs text-text-primary placeholder:text-text-secondary/60 focus:border-accent-cyan focus:outline-none"
                />
                <button
                  type="submit"
                  className="px-2.5 py-1.5 rounded-md bg-accent-cyan text-glass-surface font-semibold text-xs inline-flex items-center gap-1 hover:brightness-110"
                >
                  <Send className="w-3 h-3" />
                </button>
              </form>
            </>
          )}
        </div>
      </div>
    </div>
  );
};
