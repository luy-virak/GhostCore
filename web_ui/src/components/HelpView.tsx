import React from 'react';
import {
  ArrowLeft,
  Camera,
  Clipboard,
  Crosshair,
  EyeOff,
  Ghost,
  Globe,
  Headphones,
  KeyRound,
  Keyboard,
  OctagonAlert,
  Sparkles,
  Zap,
} from 'lucide-react';

interface HelpViewProps {
  onBack: () => void;
  onOpenSettings: () => void;
}

const HOTKEYS: Array<{ keys: string; desc: string }> = [
  { keys: 'Ctrl+Shift+H', desc: 'Toggle Capture Shield (Hidden vs. Visible)' },
  { keys: 'Ctrl+Shift+I', desc: 'Toggle Ghost Click-Through Mode' },
  { keys: 'Ctrl+Shift+M', desc: 'Show / Hide GhostCore HUD' },
  { keys: 'Ctrl+Shift+Space', desc: 'Quick-Type prompt (Enter/Esc releases focus)' },
  { keys: 'Ctrl+Shift+S', desc: 'Capture active monitor → Vision AI' },
  { keys: 'Ctrl+Shift+A', desc: 'Drag region crop → Vision AI' },
  { keys: 'Ctrl+Shift+V', desc: 'Type Armed Text via SendInput (no clipboard)' },
  { keys: 'Ctrl+Shift+X', desc: 'Global Kill Switch (aborts AI, typing & Agent)' },
  { keys: 'Ctrl+Shift+Q', desc: 'Clean Exit (<250ms)' },
];

export const HelpView: React.FC<HelpViewProps> = ({
  onBack,
  onOpenSettings,
}) => {
  return (
    <div
      data-no-drag="true"
      className="flex flex-col gap-2.5 h-full overflow-y-auto pr-1 text-xs"
    >
      {/* Header */}
      <div className="flex items-center justify-between">
        <button
          type="button"
          onClick={onBack}
          className="inline-flex items-center gap-1 px-2 py-1 rounded bg-surface-pill text-[11px] text-text-primary hover:bg-white/15"
        >
          <ArrowLeft className="w-3 h-3" /> Back to HUD
        </button>
        <button
          type="button"
          onClick={onOpenSettings}
          className="inline-flex items-center gap-1 px-2 py-1 rounded bg-status-cyan text-[11px] text-on-status-cyan hover:brightness-110"
        >
          <KeyRound className="w-3 h-3" /> Add API Key
        </button>
      </div>

      {/* 1. Quick Start */}
      <div className="rounded-md bg-surface-elevated border border-white/10 p-2.5 space-y-1.5">
        <div className="text-[11px] font-semibold uppercase tracking-wider text-accent-cyan flex items-center gap-1.5">
          <Sparkles className="w-3.5 h-3.5" /> Quick Start (30 Seconds)
        </div>
        <ol className="list-decimal list-inside space-y-1 text-[11.5px] text-text-secondary leading-relaxed">
          <li>
            Open <span className="text-text-primary font-medium">Settings</span>{' '}
            and paste your own API key (Google AI Studio, OpenRouter Free, or
            DeepSeek) — encrypted locally with Windows DPAPI — or run{' '}
            <span className="text-on-status-hidden font-medium">Local Ollama ($0)</span>.
          </li>
          <li>
            Click <span className="text-text-primary font-medium">Test Chain</span>{' '}
            to verify latency &amp; auto-failover order, then click{' '}
            <span className="text-text-primary font-medium">Save</span>.
          </li>
          <li>
            Grab anywhere on the top bar or frame to drag GhostCore across your
            screen.
          </li>
        </ol>
      </div>

      {/* 2. Status Pills — Plain-English Guide */}
      <div className="rounded-md bg-surface-elevated border border-white/10 p-2.5 space-y-2">
        <div className="text-[11px] font-semibold uppercase tracking-wider text-text-secondary">
          What Each Mode Pill Means
        </div>
        <div className="space-y-2 text-[11.5px] text-text-secondary leading-relaxed">
          <div className="flex items-start gap-2">
            <EyeOff className="w-3.5 h-3.5 text-on-status-hidden shrink-0 mt-0.5" />
            <span>
              <strong className="text-on-status-hidden">Hidden / Visible (Ctrl+Shift+H):</strong>{' '}
              <em>Hidden</em> keeps GhostCore out of screen recordings and screen
              shares. Switch to <em>Visible</em> if you want to record or share
              GhostCore itself.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Keyboard className="w-3.5 h-3.5 text-on-status-nofocus shrink-0 mt-0.5" />
            <span>
              <strong className="text-on-status-nofocus">No-Focus vs. Typing (Ctrl+Shift+Space):</strong>{' '}
              In <em>No-Focus</em> (default), you can click GhostCore buttons and
              drag the window while your main app (VS Code, Word, Chrome) keeps
              the keyboard cursor. When you need to type a question or enter an
              API key, GhostCore switches to <em>Typing</em> so your keyboard
              goes into GhostCore — pressing{' '}
              <kbd className="px-1 rounded bg-surface-pill text-[10px]">Enter</kbd>{' '}
              or <kbd className="px-1 rounded bg-surface-pill text-[10px]">Esc</kbd>{' '}
              switches right back to <em>No-Focus</em>.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Ghost className="w-3.5 h-3.5 text-on-status-cyan shrink-0 mt-0.5" />
            <span>
              <strong className="text-on-status-cyan">Ghost Mode (Click-Through):</strong>{' '}
              Lets your mouse clicks pass straight <em>through</em> GhostCore to
              click buttons behind it without moving the window. While Ghost is
              ON, you can&apos;t click GhostCore itself — to exit, right-click the{' '}
              <strong>GhostCore icon in the System Tray</strong> (bottom-right
              near the clock) and uncheck <em>Ghost Click-Through</em>, or press{' '}
              <kbd className="px-1 rounded bg-surface-pill text-[10px]">Ctrl+Shift+I</kbd>.
            </span>
          </div>
        </div>
      </div>

      {/* 3. How to Use All Features Effectively */}
      <div className="rounded-md bg-surface-elevated border border-white/10 p-2.5 space-y-2">
        <div className="text-[11px] font-semibold uppercase tracking-wider text-text-secondary">
          All Features &amp; Effective Workflows
        </div>
        <div className="space-y-2 text-[11.5px] text-text-secondary">
          <div className="flex items-start gap-2">
            <Camera className="w-3.5 h-3.5 text-accent-cyan shrink-0 mt-0.5" />
            <span>
              <strong className="text-text-primary">GPU Screen Vision:</strong>{' '}
              Pick a preset (<em>Debug</em>, <em>Meeting</em>, <em>Translate</em>)
              and press <kbd className="px-1 rounded bg-surface-pill text-[10px]">Ctrl+Shift+S</kbd>{' '}
              (full monitor) or <kbd className="px-1 rounded bg-surface-pill text-[10px]">Ctrl+Shift+A</kbd>{' '}
              (drag crop). Captured in RAM with zero temp files.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Clipboard className="w-3.5 h-3.5 text-accent-sparkle shrink-0 mt-0.5" />
            <span>
              <strong className="text-text-primary">Silent Clipboard Chips:</strong>{' '}
              Enable <em>Watch Clipboard Silently</em> in Settings. Copying any
              text pops up 1-click <em>Explain</em>, <em>Translate</em>,{' '}
              <em>Fix Code</em>, and <em>Short Reply</em> chips without stealing focus.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Zap className="w-3.5 h-3.5 text-on-status-hidden shrink-0 mt-0.5" />
            <span>
              <strong className="text-text-primary">Arm &amp; Type (No Clipboard):</strong>{' '}
              Click <em>Arm Text</em> on any answer, click your target input box,
              and press <kbd className="px-1 rounded bg-surface-pill text-[10px]">Ctrl+Shift+V</kbd>.
              Supports English, Chinese, Khmer &amp; emoji. Adjust 0ms Instant vs.
              Natural cadence in Settings.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Globe className="w-3.5 h-3.5 text-accent-cyan shrink-0 mt-0.5" />
            <span>
              <strong className="text-text-primary">Web Workspace:</strong>{' '}
              Open <em>Web</em> tab for embedded ChatGPT, Gemini, Claude, or any
              custom URL. Highlight text and click <em>Arm Selection</em>.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Crosshair className="w-3.5 h-3.5 text-on-status-amber shrink-0 mt-0.5" />
            <span>
              <strong className="text-text-primary">Screen Agent:</strong>{' '}
              Enter a goal in the <em>Agent</em> tab. GhostCore highlights targets
              with a glowing crosshair and pauses on <em>Preview &amp; Confirm</em>{' '}
              or risky actions (Submit, Delete, Pay, Send).
            </span>
          </div>
          <div className="flex items-start gap-2">
            <Headphones className="w-3.5 h-3.5 text-accent-purple shrink-0 mt-0.5" />
            <span>
              <strong className="text-text-primary">Offline Live Audio &amp; $0 TTS:</strong>{' '}
              Place <code className="text-[10px] text-on-surface-code">ggml-base.en.bin</code>{' '}
              in <code className="text-[10px] text-on-surface-code">%APPDATA%\GhostCore\models\</code>,
              toggle <em>Audio</em>, then click <em>Summarize Last 2 Min</em> or{' '}
              <em>Suggest Reply</em>. Toggle <em>TTS</em> to speak answers locally.
            </span>
          </div>
          <div className="flex items-start gap-2">
            <OctagonAlert className="w-3.5 h-3.5 text-on-status-danger shrink-0 mt-0.5" />
            <span>
              <strong className="text-on-status-danger">Global Kill Switch:</strong>{' '}
              Press <kbd className="px-1 rounded bg-surface-pill text-[10px]">Ctrl+Shift+X</kbd>{' '}
              anytime to immediately halt AI streams, typing, TTS, and Agent clicks.
            </span>
          </div>
        </div>
      </div>

      {/* 4. Hotkey Cheatsheet */}
      <div className="rounded-md bg-surface-code border border-white/10 p-2.5 space-y-1.5">
        <div className="text-[11px] font-semibold uppercase tracking-wider text-text-secondary">
          Global Hotkey Cheatsheet
        </div>
        <div className="divide-y divide-white/5">
          {HOTKEYS.map((hk) => (
            <div
              key={hk.keys}
              className="py-1 flex items-center justify-between gap-2 text-[11px]"
            >
              <kbd className="px-1.5 py-0.5 rounded bg-surface-pill font-mono text-[10px] text-accent-cyan shrink-0">
                {hk.keys}
              </kbd>
              <span className="text-text-secondary text-right">{hk.desc}</span>
            </div>
          ))}
        </div>
      </div>
    </div>
  );
};
