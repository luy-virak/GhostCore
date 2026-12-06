import React, { useState } from 'react';
import { Check, Copy, Zap } from 'lucide-react';

interface MarkdownCardProps {
  content: string;
  onCopy: (text: string) => void;
  onArm: (text: string) => void;
}

interface Segment {
  kind: 'text' | 'code';
  lang?: string;
  body: string;
}

function parseSegments(markdown: string): Segment[] {
  const segments: Segment[] = [];
  const fence = /```([\w+-]*)\n([\s\S]*?)```/g;
  let lastIndex = 0;
  let match: RegExpExecArray | null;

  while ((match = fence.exec(markdown)) !== null) {
    if (match.index > lastIndex) {
      segments.push({
        kind: 'text',
        body: markdown.slice(lastIndex, match.index),
      });
    }
    segments.push({
      kind: 'code',
      lang: match[1] || 'code',
      body: match[2].replace(/\n$/, ''),
    });
    lastIndex = fence.lastIndex;
  }

  if (lastIndex < markdown.length) {
    segments.push({ kind: 'text', body: markdown.slice(lastIndex) });
  }
  return segments;
}

export const MarkdownCard: React.FC<MarkdownCardProps> = ({
  content,
  onCopy,
  onArm,
}) => {
  const [copiedIdx, setCopiedIdx] = useState<number | null>(null);
  const [armedIdx, setArmedIdx] = useState<number | null>(null);

  if (!content) {
    return (
      <p className="text-xs text-text-secondary/80 leading-relaxed">
        Ready. Press <kbd className="px-1 py-0.5 rounded bg-surface-pill text-[10px]">Ctrl+Shift+S</kbd>{' '}
        to capture screen,{' '}
        <kbd className="px-1 py-0.5 rounded bg-surface-pill text-[10px]">Ctrl+Shift+A</kbd> to crop, or{' '}
        <kbd className="px-1 py-0.5 rounded bg-surface-pill text-[10px]">Ctrl+Shift+Space</kbd> to quick-type.
      </p>
    );
  }

  const segments = parseSegments(content);

  return (
    <div className="space-y-2.5 text-[12.5px] leading-relaxed text-text-primary select-text">
      {segments.map((seg, idx) =>
        seg.kind === 'code' ? (
          <div
            key={idx}
            className="rounded-md bg-surface-code border border-white/10 overflow-hidden"
          >
            <div className="flex items-center justify-between px-2.5 py-1 border-b border-white/10 bg-white/[0.03]">
              <span className="text-[10px] font-mono uppercase tracking-wider text-text-secondary">
                {seg.lang}
              </span>
              <div className="flex items-center gap-1.5">
                <button
                  type="button"
                  onClick={() => {
                    onArm(seg.body);
                    setArmedIdx(idx);
                    setTimeout(() => setArmedIdx(null), 1200);
                  }}
                  className="inline-flex items-center gap-1 px-1.5 py-0.5 rounded bg-status-cyan/70 text-on-status-cyan text-[10px] hover:bg-status-cyan"
                >
                  <Zap className="w-2.5 h-2.5" />
                  {armedIdx === idx ? 'Armed' : 'Arm'}
                </button>
                <button
                  type="button"
                  onClick={() => {
                    onCopy(seg.body);
                    setCopiedIdx(idx);
                    setTimeout(() => setCopiedIdx(null), 1200);
                  }}
                  className="inline-flex items-center gap-1 px-1.5 py-0.5 rounded bg-surface-pill text-text-primary text-[10px] hover:bg-white/15"
                >
                  {copiedIdx === idx ? (
                    <Check className="w-2.5 h-2.5 text-on-status-hidden" />
                  ) : (
                    <Copy className="w-2.5 h-2.5" />
                  )}
                  {copiedIdx === idx ? 'Copied' : 'Copy'}
                </button>
              </div>
            </div>
            <pre className="p-2.5 overflow-x-auto text-[11.5px] font-mono text-on-surface-code whitespace-pre">
              {seg.body}
            </pre>
          </div>
        ) : (
          <div key={idx} className="whitespace-pre-wrap break-words">
            {seg.body.trim()}
          </div>
        ),
      )}
    </div>
  );
};
