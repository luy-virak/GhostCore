export interface ProviderConfig {
  id: string;
  name: string;
  base_url: string;
  api_key: string;
  model: string;
  supports_vision: boolean;
  enabled: boolean;
  is_local: boolean;
  timeout_ms: number;
}

export interface PresetPrompt {
  id: string;
  label: string;
  system_prompt: string;
  user_prefix: string;
}

export interface ProviderTestResult {
  provider_id: string;
  provider_name: string;
  reachable: boolean;
  status_code: number;
  latency_ms: number;
  detail: string;
}

export interface AgentGuardrails {
  autoClickLoop: boolean;
  highlight400ms: boolean;
  confirmRiskyActions: boolean;
  autoAdvance: boolean;
  maxSteps: number;
  cooldownMs: number;
}

export interface PlannedAction {
  action: string;
  x_norm: number;
  y_norm: number;
  text: string;
  label: string;
  intent: string;
  confidence: number;
  is_risky: boolean;
}

export interface AgentSnapshot {
  running: boolean;
  waitingForApproval: boolean;
  statusText: string;
  pendingAction: PlannedAction;
  stepLog: string[];
}

export interface HostStatePayload {
  visible: boolean;
  captureProtected: boolean;
  clickThrough: boolean;
  quickTypeMode: boolean;
  opacity: number;
  testClickCount: number;
  watchClipboard: boolean;
  typingCadenceMs: number;
  followDesktopWatchdog: boolean;
  isStreaming: boolean;
  isTestingChain: boolean;
  isTypingArmed: boolean;
  armedCharCount: number;
  activeProvider: string;
  captureStatus: string;
  clipboardCandidate: string;
  providers: ProviderConfig[];
  presets: PresetPrompt[];
  agent: AgentSnapshot;
  activeWebTab: string;
  audioActive: boolean;
  audioStatus: string;
  ttsEnabled: boolean;
}

export type HostToUiMessage =
  | { type: 'state_sync'; payload: HostStatePayload }
  | { type: 'stream_start' }
  | { type: 'stream_token'; token: string }
  | { type: 'stream_provider'; provider_name: string }
  | { type: 'stream_failover'; from: string; to: string; status_code: number }
  | { type: 'stream_complete'; provider_name: string }
  | { type: 'stream_error'; message: string }
  | { type: 'provider_test'; result: ProviderTestResult }
  | { type: 'quick_type_focus' };

export type UiToHostMessage =
  | { type: 'ui_ready' }
  | { type: 'begin_drag' }
  | { type: 'drag_move' }
  | { type: 'end_drag' }
  | { type: 'toggle_capture_shield' }
  | { type: 'toggle_click_through' }
  | { type: 'toggle_quick_type' }
  | { type: 'enter_quick_type' }
  | { type: 'exit_quick_type' }
  | { type: 'hide_hud' }
  | { type: 'set_opacity'; opacity: number }
  | { type: 'test_click' }
  | { type: 'switch_to_imgui' }
  | { type: 'capture_full_screen' }
  | { type: 'capture_region' }
  | { type: 'submit_prompt'; prompt: string; preset_id: string }
  | { type: 'submit_custom_messages'; system_prompt: string; user_prompt: string }
  | { type: 'cancel_stream' }
  | { type: 'copy_text'; text: string }
  | { type: 'arm_text'; text: string }
  | { type: 'type_armed_text' }
  | { type: 'abort_all' }
  | { type: 'toggle_watch_clipboard'; enabled: boolean }
  | { type: 'dismiss_clipboard' }
  | {
      type: 'save_config';
      providers: ProviderConfig[];
      opacity: number;
      typing_cadence_ms: number;
      watch_clipboard: boolean;
      follow_desktop_watchdog: boolean;
    }
  | { type: 'test_failover_chain'; providers: ProviderConfig[] }
  | { type: 'start_agent'; goal: string; guardrails: AgentGuardrails }
  | { type: 'approve_agent' }
  | { type: 'skip_agent' }
  | { type: 'abort_agent' }
  | { type: 'web_workspace_open'; tab: string; url: string }
  | { type: 'web_workspace_close' }
  | { type: 'web_workspace_arm_selection' }
  | { type: 'toggle_live_audio' }
  | { type: 'summarize_last_2min' }
  | { type: 'suggest_audio_reply' }
  | { type: 'toggle_tts'; enabled: boolean };

interface WebView2Bridge {
  postMessage: (message: string) => void;
  addEventListener: (
    type: 'message',
    listener: (ev: { data: unknown }) => void,
  ) => void;
  removeEventListener: (
    type: 'message',
    listener: (ev: { data: unknown }) => void,
  ) => void;
}

declare global {
  interface Window {
    chrome?: {
      webview?: WebView2Bridge;
    };
  }
}

export function postToHost(msg: UiToHostMessage): void {
  const wv = window.chrome?.webview;
  if (wv) {
    wv.postMessage(JSON.stringify(msg));
  }
}

export function subscribeHost(
  handler: (msg: HostToUiMessage) => void,
): () => void {
  const wv = window.chrome?.webview;
  if (!wv) {
    return () => {};
  }
  const listener = (ev: { data: unknown }) => {
    try {
      const parsed =
        typeof ev.data === 'string'
          ? (JSON.parse(ev.data) as HostToUiMessage)
          : (ev.data as HostToUiMessage);
      if (parsed && typeof parsed.type === 'string') {
        handler(parsed);
      }
    } catch {
      // Ignore malformed host messages.
    }
  };
  wv.addEventListener('message', listener);
  return () => wv.removeEventListener('message', listener);
}
