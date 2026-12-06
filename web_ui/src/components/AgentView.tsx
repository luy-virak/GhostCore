import React, { useState } from 'react';
import {
  Crosshair,
  OctagonAlert,
  Play,
  SkipForward,
  AlertTriangle,
} from 'lucide-react';
import { AgentGuardrails, AgentSnapshot } from '../bridge';

interface AgentViewProps {
  agent: AgentSnapshot;
  onStart: (goal: string, guardrails: AgentGuardrails) => void;
  onApprove: () => void;
  onSkip: () => void;
  onAbort: () => void;
}

export const AgentView: React.FC<AgentViewProps> = ({
  agent,
  onStart,
  onApprove,
  onSkip,
  onAbort,
}) => {
  const [goal, setGoal] = useState('');
  const [guardrails, setGuardrails] = useState<AgentGuardrails>({
    autoClickLoop: false,
    highlight400ms: true,
    confirmRiskyActions: true,
    autoAdvance: true,
    maxSteps: 5,
    cooldownMs: 1500,
  });

  const handleRun = (e: React.FormEvent) => {
    e.preventDefault();
    if (!goal.trim() || agent.running) return;
    onStart(goal.trim(), guardrails);
  };

  const recentSteps = agent.stepLog.slice(-3);

  return (
    <div className="flex flex-col gap-2.5 h-full">
      {/* Mode Switcher */}
      <div className="grid grid-cols-2 gap-1.5 p-1 rounded-md bg-surface-code border border-white/10">
        <button
          type="button"
          onClick={() =>
            setGuardrails((g) => ({ ...g, autoClickLoop: false }))
          }
          className={`py-1.5 rounded text-xs font-medium transition ${
            !guardrails.autoClickLoop
              ? 'bg-status-cyan text-on-status-cyan'
              : 'text-text-secondary hover:text-text-primary'
          }`}
        >
          Preview &amp; Confirm
        </button>
        <button
          type="button"
          onClick={() => setGuardrails((g) => ({ ...g, autoClickLoop: true }))}
          className={`py-1.5 rounded text-xs font-medium transition ${
            guardrails.autoClickLoop
              ? 'bg-status-amber text-on-status-amber'
              : 'text-text-secondary hover:text-text-primary'
          }`}
        >
          Auto-Click Loop (5x)
        </button>
      </div>

      {/* Guardrail Toggles */}
      <div className="flex flex-wrap items-center gap-x-3 gap-y-1 text-[11px] text-text-secondary px-0.5">
        <label className="inline-flex items-center gap-1.5 cursor-pointer">
          <input
            type="checkbox"
            checked={guardrails.highlight400ms}
            onChange={(e) =>
              setGuardrails((g) => ({ ...g, highlight400ms: e.target.checked }))
            }
            className="rounded border-white/20 bg-surface-pill text-accent-cyan focus:ring-0"
          />
          Highlight 400ms
        </label>
        <label className="inline-flex items-center gap-1.5 cursor-pointer">
          <input
            type="checkbox"
            checked={guardrails.confirmRiskyActions}
            onChange={(e) =>
              setGuardrails((g) => ({
                ...g,
                confirmRiskyActions: e.target.checked,
              }))
            }
            className="rounded border-white/20 bg-surface-pill text-on-status-amber focus:ring-0"
          />
          Confirm Risky
        </label>
        <label className="inline-flex items-center gap-1.5 cursor-pointer">
          <input
            type="checkbox"
            checked={guardrails.autoAdvance}
            onChange={(e) =>
              setGuardrails((g) => ({ ...g, autoAdvance: e.target.checked }))
            }
            className="rounded border-white/20 bg-surface-pill text-accent-sparkle focus:ring-0"
          />
          Auto-Advance
        </label>
      </div>

      {/* Goal Input */}
      <form onSubmit={handleRun} className="flex gap-1.5">
        <input
          value={goal}
          onChange={(e) => setGoal(e.target.value)}
          placeholder="Goal: e.g. Click Settings → Dark Mode"
          className="flex-1 px-2.5 py-1.5 rounded-md bg-surface-code border border-white/10 text-xs text-text-primary placeholder:text-text-secondary/60 focus:border-accent-cyan focus:outline-none"
        />
        <button
          type="submit"
          disabled={agent.running || !goal.trim()}
          className="px-3 py-1.5 rounded-md bg-accent-cyan text-glass-surface font-semibold text-xs inline-flex items-center gap-1 hover:brightness-110 disabled:opacity-40"
        >
          <Play className="w-3 h-3" />
          Run
        </button>
      </form>

      {/* Live Status */}
      <div className="flex items-center gap-1.5 text-[11px] text-on-status-cyan">
        <Crosshair className="w-3.5 h-3.5 shrink-0" />
        <span className="truncate">{agent.statusText || 'Idle'}</span>
      </div>

      {/* Pending Action Approval Card */}
      {agent.waitingForApproval && (
        <div
          className={`rounded-md border p-2.5 space-y-2 ${
            agent.pendingAction.is_risky
              ? 'bg-status-amber/90 border-on-status-amber/70'
              : 'bg-status-cyan/50 border-accent-cyan/60'
          }`}
        >
          <div className="flex items-center justify-between text-xs font-semibold">
            <span className="flex items-center gap-1.5">
              {agent.pendingAction.is_risky && (
                <AlertTriangle className="w-3.5 h-3.5 text-on-status-amber" />
              )}
              {agent.pendingAction.action.toUpperCase()}:{' '}
              {agent.pendingAction.label}
            </span>
            <span className="font-mono text-[11px]">
              {Math.round(agent.pendingAction.confidence * 100)}%
            </span>
          </div>
          {agent.pendingAction.intent && (
            <p className="text-[11px] text-text-primary/80">
              {agent.pendingAction.intent}
            </p>
          )}
          <div className="flex gap-2">
            <button
              type="button"
              onClick={onApprove}
              className="flex-1 py-1.5 rounded bg-status-hidden text-on-status-hidden font-semibold text-xs hover:brightness-110"
            >
              Click Now
            </button>
            <button
              type="button"
              onClick={onSkip}
              className="px-3 py-1.5 rounded bg-surface-pill text-text-primary text-xs inline-flex items-center gap-1 hover:bg-white/15"
            >
              <SkipForward className="w-3 h-3" />
              Skip
            </button>
          </div>
        </div>
      )}

      {/* Compact 3-Line Step Log */}
      <div className="flex-1 min-h-[76px] rounded-md bg-surface-code border border-white/10 p-2 space-y-1 overflow-y-auto">
        <div className="text-[10px] uppercase tracking-wider text-text-secondary">
          Step Log (Last 3)
        </div>
        {recentSteps.length === 0 ? (
          <p className="text-[11px] text-text-secondary/60">
            No steps executed yet.
          </p>
        ) : (
          recentSteps.map((line, i) => (
            <div key={i} className="text-[11px] font-mono text-on-surface-code truncate">
              {line}
            </div>
          ))
        )}
      </div>

      {/* Red Global Kill Switch */}
      <button
        type="button"
        onClick={onAbort}
        className="w-full py-2 rounded-md bg-status-danger border border-on-status-danger/40 text-on-status-danger font-semibold text-xs inline-flex items-center justify-center gap-1.5 hover:bg-red-900/80"
      >
        <OctagonAlert className="w-3.5 h-3.5" />
        Abort (Ctrl+Shift+X)
      </button>
    </div>
  );
};
