import React, { useState } from 'react';
import {
  GripVertical,
  Plus,
  ShieldCheck,
  Trash2,
  Play,
  Save,
  Monitor,
  Layers,
} from 'lucide-react';
import { ProviderConfig, ProviderTestResult } from '../bridge';

interface SettingsViewProps {
  providers: ProviderConfig[];
  opacity: number;
  typingCadenceMs: number;
  watchClipboard: boolean;
  followDesktopWatchdog: boolean;
  isTestingChain: boolean;
  testResults: Record<string, ProviderTestResult>;
  onOpacityChange: (val: number) => void;
  onSave: (
    providers: ProviderConfig[],
    typingCadenceMs: number,
    watchClipboard: boolean,
    followDesktopWatchdog: boolean,
  ) => void;
  onTestChain: (providers: ProviderConfig[]) => void;
  onSwitchToImGui: () => void;
}

export const SettingsView: React.FC<SettingsViewProps> = ({
  providers: initialProviders,
  opacity,
  typingCadenceMs: initialCadence,
  watchClipboard: initialWatchClip,
  followDesktopWatchdog: initialWatchdog,
  isTestingChain,
  testResults,
  onOpacityChange,
  onSave,
  onTestChain,
  onSwitchToImGui,
}) => {
  const [providers, setProviders] = useState<ProviderConfig[]>(initialProviders);
  const [cadenceMs, setCadenceMs] = useState<number>(initialCadence);
  const [watchClip, setWatchClip] = useState<boolean>(initialWatchClip);
  const [watchdog, setWatchdog] = useState<boolean>(initialWatchdog);
  const [dragIdx, setDragIdx] = useState<number | null>(null);
  const [savedToast, setSavedToast] = useState(false);

  const updateProvider = (index: number, patch: Partial<ProviderConfig>) => {
    setProviders((prev) =>
      prev.map((p, i) => (i === index ? { ...p, ...patch } : p)),
    );
  };

  const handleDrop = (targetIdx: number) => {
    if (dragIdx === null || dragIdx === targetIdx) {
      setDragIdx(null);
      return;
    }
    setProviders((prev) => {
      const copy = [...prev];
      const [moved] = copy.splice(dragIdx, 1);
      copy.splice(targetIdx, 0, moved);
      return copy;
    });
    setDragIdx(null);
  };

  const addProvider = () => {
    setProviders((prev) => [
      ...prev,
      {
        id: `custom-${Date.now()}`,
        name: 'Custom Provider',
        base_url: 'https://api.openai.com/v1',
        api_key: '',
        model: 'gpt-4o-mini',
        supports_vision: false,
        enabled: true,
        is_local: false,
        timeout_ms: 12000,
      },
    ]);
  };

  const removeProvider = (index: number) => {
    if (providers.length <= 1) return;
    setProviders((prev) => prev.filter((_, i) => i !== index));
  };

  const handleSave = () => {
    onSave(providers, cadenceMs, watchClip, watchdog);
    setSavedToast(true);
    setTimeout(() => setSavedToast(false), 1500);
  };

  return (
    <div className="flex flex-col gap-3 h-full overflow-y-auto pr-1">
      {/* Stealth & Runtime Controls */}
      <div className="rounded-md bg-surface-elevated border border-white/10 p-2.5 space-y-2.5">
        <div className="flex items-center justify-between">
          <span className="text-[11px] font-semibold uppercase tracking-wider text-text-secondary flex items-center gap-1.5">
            <ShieldCheck className="w-3.5 h-3.5 text-on-status-hidden" />
            Stealth &amp; Desktop Controls
          </span>
          <button
            type="button"
            onClick={onSwitchToImGui}
            className="inline-flex items-center gap-1 px-2 py-0.5 rounded bg-surface-pill text-[10px] text-text-secondary hover:text-text-primary border border-white/10"
            title="Switch to single-process DX11 Dear ImGui HUD"
          >
            <Layers className="w-3 h-3" />
            ImGui Fallback
          </button>
        </div>

        {/* Opacity Slider */}
        <div className="space-y-1">
          <div className="flex justify-between text-[11px]">
            <span className="text-text-secondary">Glass Opacity</span>
            <span className="font-mono text-accent-cyan">
              {Math.round(opacity * 100)}%
            </span>
          </div>
          <input
            type="range"
            min={30}
            max={100}
            value={Math.round(opacity * 100)}
            onChange={(e) => onOpacityChange(Number(e.target.value) / 100)}
            className="w-full accent-accent-cyan h-1.5 bg-surface-pill rounded-lg cursor-pointer"
          />
        </div>

        {/* Armed Typing Cadence */}
        <div className="space-y-1">
          <div className="flex justify-between text-[11px]">
            <span className="text-text-secondary">Armed Typing Cadence</span>
            <span className="font-mono text-accent-sparkle">
              {cadenceMs === 0 ? 'Instant (0ms)' : `Natural (~${cadenceMs}ms)`}
            </span>
          </div>
          <div className="flex items-center gap-2">
            <input
              type="range"
              min={0}
              max={80}
              value={cadenceMs}
              onChange={(e) => setCadenceMs(Number(e.target.value))}
              className="flex-1 accent-accent-sparkle h-1.5 bg-surface-pill rounded-lg cursor-pointer"
            />
            <button
              type="button"
              onClick={() => setCadenceMs(0)}
              className="px-1.5 py-0.5 rounded text-[10px] bg-surface-pill text-text-secondary hover:text-text-primary"
            >
              0ms
            </button>
            <button
              type="button"
              onClick={() => setCadenceMs(40)}
              className="px-1.5 py-0.5 rounded text-[10px] bg-surface-pill text-text-secondary hover:text-text-primary"
            >
              Natural
            </button>
          </div>
        </div>

        {/* Checkboxes */}
        <div className="grid grid-cols-1 gap-1.5 pt-1">
          <label className="flex items-center justify-between text-xs cursor-pointer">
            <span className="text-text-primary">Watch Clipboard Silently</span>
            <input
              type="checkbox"
              checked={watchClip}
              onChange={(e) => setWatchClip(e.target.checked)}
              className="rounded border-white/20 bg-surface-pill text-accent-cyan focus:ring-0"
            />
          </label>
          <label className="flex items-center justify-between text-xs cursor-pointer">
            <span className="text-text-primary flex items-center gap-1.5">
              <Monitor className="w-3.5 h-3.5 text-on-status-amber" />
              Follow Active Input Desktop Watchdog
            </span>
            <input
              type="checkbox"
              checked={watchdog}
              onChange={(e) => setWatchdog(e.target.checked)}
              className="rounded border-white/20 bg-surface-pill text-on-status-amber focus:ring-0"
            />
          </label>
        </div>
      </div>

      {/* Multi-AI Failover Chain (Drag to Reorder) */}
      <div className="space-y-2">
        <div className="flex items-center justify-between">
          <span className="text-[11px] font-semibold uppercase tracking-wider text-text-secondary">
            Multi-AI Failover Chain (DPAPI Vault)
          </span>
          <div className="flex items-center gap-1.5">
            <button
              type="button"
              onClick={addProvider}
              className="inline-flex items-center gap-1 px-2 py-1 rounded bg-surface-pill text-[11px] hover:bg-white/15"
            >
              <Plus className="w-3 h-3" /> Add
            </button>
            <button
              type="button"
              disabled={isTestingChain}
              onClick={() => onTestChain(providers)}
              className="inline-flex items-center gap-1 px-2 py-1 rounded bg-status-cyan text-on-status-cyan text-[11px] hover:brightness-110 disabled:opacity-50"
            >
              <Play className="w-3 h-3" />
              {isTestingChain ? 'Testing...' : 'Test Chain'}
            </button>
          </div>
        </div>

        <div className="space-y-2">
          {providers.map((p, idx) => {
            const res = testResults[p.id];
            return (
              <div
                key={p.id}
                draggable
                onDragStart={() => setDragIdx(idx)}
                onDragOver={(e) => e.preventDefault()}
                onDrop={() => handleDrop(idx)}
                className="rounded-md bg-surface-elevated border border-white/10 p-2.5 space-y-2"
              >
                <div className="flex items-center justify-between gap-2">
                  <div className="flex items-center gap-1.5 min-w-0">
                    <GripVertical className="w-3.5 h-3.5 text-text-secondary cursor-grab shrink-0" />
                    <input
                      type="checkbox"
                      checked={p.enabled}
                      onChange={(e) =>
                        updateProvider(idx, { enabled: e.target.checked })
                      }
                      className="rounded border-white/20 bg-surface-pill text-accent-cyan focus:ring-0"
                    />
                    <span className="text-xs font-semibold truncate">
                      #{idx + 1} {p.name}
                    </span>
                    {res && (
                      <span
                        className={`px-1.5 py-0.5 rounded-full text-[10px] font-mono ${
                          res.reachable
                            ? 'bg-status-hidden text-on-status-hidden'
                            : 'bg-status-danger text-on-status-danger'
                        }`}
                      >
                        {res.reachable
                          ? `${Math.round(res.latency_ms)}ms`
                          : res.detail}
                      </span>
                    )}
                  </div>
                  <button
                    type="button"
                    onClick={() => removeProvider(idx)}
                    className="p-1 rounded text-text-secondary hover:text-on-status-danger hover:bg-status-danger/40"
                  >
                    <Trash2 className="w-3 h-3" />
                  </button>
                </div>

                <div className="grid grid-cols-2 gap-1.5 text-[11px]">
                  <input
                    value={p.name}
                    onChange={(e) => updateProvider(idx, { name: e.target.value })}
                    placeholder="Provider Name"
                    className="px-2 py-1 rounded bg-surface-code border border-white/10 text-text-primary focus:border-accent-cyan focus:outline-none"
                  />
                  <input
                    value={p.model}
                    onChange={(e) => updateProvider(idx, { model: e.target.value })}
                    placeholder="Model ID"
                    className="px-2 py-1 rounded bg-surface-code border border-white/10 text-text-primary font-mono focus:border-accent-cyan focus:outline-none"
                  />
                  <input
                    value={p.base_url}
                    onChange={(e) =>
                      updateProvider(idx, { base_url: e.target.value })
                    }
                    placeholder="Base URL"
                    className="col-span-2 px-2 py-1 rounded bg-surface-code border border-white/10 text-text-primary font-mono focus:border-accent-cyan focus:outline-none"
                  />
                  <input
                    type="password"
                    value={p.api_key}
                    onChange={(e) =>
                      updateProvider(idx, { api_key: e.target.value })
                    }
                    placeholder="API Key (DPAPI encrypted on save)"
                    className="col-span-2 px-2 py-1 rounded bg-surface-code border border-white/10 text-text-primary font-mono focus:border-accent-cyan focus:outline-none"
                  />
                </div>

                <div className="flex items-center justify-between text-[11px] text-text-secondary">
                  <div className="flex items-center gap-3">
                    <label className="inline-flex items-center gap-1 cursor-pointer">
                      <input
                        type="checkbox"
                        checked={p.supports_vision}
                        onChange={(e) =>
                          updateProvider(idx, {
                            supports_vision: e.target.checked,
                          })
                        }
                        className="rounded border-white/20 bg-surface-pill text-accent-cyan focus:ring-0"
                      />
                      Vision
                    </label>
                    <label className="inline-flex items-center gap-1 cursor-pointer">
                      <input
                        type="checkbox"
                        checked={p.is_local}
                        onChange={(e) =>
                          updateProvider(idx, { is_local: e.target.checked })
                        }
                        className="rounded border-white/20 bg-surface-pill text-accent-purple focus:ring-0"
                      />
                      Local
                    </label>
                  </div>
                  <span className="font-mono text-[10px]">
                    {p.timeout_ms}ms timeout
                  </span>
                </div>
              </div>
            );
          })}
        </div>
      </div>

      {/* Save Vault CTA */}
      <button
        type="button"
        onClick={handleSave}
        className="w-full py-2 rounded-md bg-status-hidden text-on-status-hidden font-semibold text-xs inline-flex items-center justify-center gap-1.5 hover:brightness-110 shrink-0"
      >
        <Save className="w-3.5 h-3.5" />
        {savedToast ? 'Saved to Windows DPAPI Vault!' : 'Save Settings & Encrypt Keys'}
      </button>
    </div>
  );
};
