import React, { useState } from 'react';
import { Globe, Zap, X } from 'lucide-react';

interface WebWorkspaceViewProps {
  activeTab: string;
  onOpenTab: (tab: string, url: string) => void;
  onCloseWorkspace: () => void;
  onArmSelection: () => void;
}

const PRESET_TABS = [
  { id: 'chatgpt', label: 'ChatGPT', url: 'https://chatgpt.com' },
  { id: 'gemini', label: 'Gemini', url: 'https://gemini.google.com' },
  { id: 'claude', label: 'Claude', url: 'https://claude.ai' },
];

export const WebWorkspaceView: React.FC<WebWorkspaceViewProps> = ({
  activeTab,
  onOpenTab,
  onCloseWorkspace,
  onArmSelection,
}) => {
  const [customUrl, setCustomUrl] = useState('https://perplexity.ai');
  const [armedToast, setArmedToast] = useState(false);

  const handleOpenCustom = (e: React.FormEvent) => {
    e.preventDefault();
    const normalized = customUrl.startsWith('http')
      ? customUrl
      : `https://${customUrl}`;
    onOpenTab('custom', normalized);
  };

  return (
    <div className="flex flex-col gap-2.5 h-full">
      {/* Workspace Tabs */}
      <div className="flex items-center gap-1.5">
        {PRESET_TABS.map((tab) => (
          <button
            key={tab.id}
            type="button"
            onClick={() => onOpenTab(tab.id, tab.url)}
            className={`px-2.5 py-1 rounded-full text-[11px] font-medium transition ${
              activeTab === tab.id
                ? 'bg-status-cyan text-on-status-cyan border border-accent-cyan/40'
                : 'bg-surface-pill text-text-secondary hover:text-text-primary'
            }`}
          >
            {tab.label}
          </button>
        ))}
        <div className="flex-1" />
        <button
          type="button"
          onClick={() => {
            onArmSelection();
            setArmedToast(true);
            setTimeout(() => setArmedToast(false), 1400);
          }}
          className="inline-flex items-center gap-1 px-2.5 py-1 rounded-full bg-status-hidden text-on-status-hidden text-[11px] font-semibold hover:brightness-110"
        >
          <Zap className="w-3 h-3" />
          {armedToast ? 'Armed!' : 'Arm Selection'}
        </button>
        {activeTab && (
          <button
            type="button"
            onClick={onCloseWorkspace}
            className="p-1 rounded-full bg-surface-pill text-text-secondary hover:text-text-primary"
            title="Close Web Workspace"
          >
            <X className="w-3 h-3" />
          </button>
        )}
      </div>

      {/* Custom URL Bar */}
      <form onSubmit={handleOpenCustom} className="flex gap-1.5">
        <div className="relative flex-1">
          <Globe className="w-3.5 h-3.5 text-text-secondary absolute left-2.5 top-1/2 -translate-y-1/2" />
          <input
            value={customUrl}
            onChange={(e) => setCustomUrl(e.target.value)}
            placeholder="https://custom-ai-or-docs.example"
            className="w-full pl-8 pr-2.5 py-1.5 rounded-md bg-surface-code border border-white/10 text-xs text-text-primary focus:border-accent-cyan focus:outline-none"
          />
        </div>
        <button
          type="submit"
          className="px-3 py-1.5 rounded-md bg-surface-pill text-xs font-medium hover:bg-white/15"
        >
          Go
        </button>
      </form>

      {/* Native Embedded WebView2 Viewport Placeholder */}
      <div className="flex-1 rounded-md bg-surface-code/60 border border-dashed border-white/15 flex flex-col items-center justify-center text-center p-4 gap-2">
        <Globe className="w-6 h-6 text-accent-cyan/70" />
        <p className="text-xs text-text-primary font-medium">
          {activeTab
            ? `Active WebView2 Workspace: ${activeTab.toUpperCase()}`
            : 'Choose ChatGPT, Gemini, Claude, or enter a Custom URL'}
        </p>
        <p className="text-[11px] text-text-secondary max-w-[300px]">
          Highlight any answer inside the embedded tab and click{' '}
          <span className="text-on-status-hidden font-medium">Arm Selection</span>{' '}
          to inject it via <kbd className="px-1 rounded bg-surface-pill">Ctrl+Shift+V</kbd>{' '}
          without touching your clipboard.
        </p>
      </div>
    </div>
  );
};
