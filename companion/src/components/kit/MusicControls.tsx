import type { ReactNode } from 'react';
import Knob from '../Knob';
import { KitButton } from './Primitives';

export { Knob };

export function KitEncoder({
  label,
  onStep,
  className = '',
}: {
  label: string;
  onStep: (delta: number) => void;
  className?: string;
}) {
  return (
    <div className={`kit-encoder ${className}`.trim()} aria-label={label}>
      <KitButton variant="nudge" onClick={() => onStep(-1)} aria-label={`${label} decrement`}>-</KitButton>
      <span>{label}</span>
      <KitButton variant="nudge" onClick={() => onStep(1)} aria-label={`${label} increment`}>+</KitButton>
    </div>
  );
}

export function KitPad({
  id,
  name,
  subtitle,
  active,
  selected,
  onTrigger,
}: {
  id: number;
  name: string;
  subtitle?: string;
  active?: boolean;
  selected?: boolean;
  onTrigger: () => void;
}) {
  return (
    <button
      type="button"
      className={`pad${active ? ' active' : ''}${selected ? ' selected' : ''}`}
      onPointerDown={onTrigger}
      aria-label={`Trigger pad ${id} ${name}`}
    >
      <strong>{id}</strong>
      <span>{name}</span>
      {subtitle && <small className="pad-sample">{subtitle}</small>}
    </button>
  );
}

export function KitPadBankButton({
  letter,
  active,
  onClick,
}: {
  letter: string;
  active?: boolean;
  onClick: () => void;
}) {
  return (
    <KitButton variant="toggle" active={active} onClick={onClick} aria-label={`Pad bank ${letter}`}>
      {letter}
    </KitButton>
  );
}

export function KitStepGridCell({
  active,
  current,
  onClick,
  ariaLabel,
}: {
  active?: boolean;
  current?: boolean;
  onClick: () => void;
  ariaLabel: string;
}) {
  return (
    <button
      type="button"
      className={`step-cell${active ? ' on' : ''}${current ? ' current' : ''}`}
      onClick={onClick}
      aria-label={ariaLabel}
    />
  );
}

export function KitSongStepCard({
  index,
  name,
  bars,
  repeats,
  tempoBpm,
  transportBpm,
  missing,
  selected,
  playing,
  dragging,
  dropTarget,
  onPointerDown,
  onContextMenu,
  children,
}: {
  index: number;
  name: string;
  bars: number;
  repeats: number;
  tempoBpm: number;
  transportBpm?: number;
  missing?: boolean;
  selected?: boolean;
  playing?: boolean;
  dragging?: boolean;
  dropTarget?: boolean;
  onPointerDown?: React.PointerEventHandler<HTMLDivElement>;
  onContextMenu?: React.MouseEventHandler<HTMLDivElement>;
  children?: ReactNode;
}) {
  return (
    <div
      role="listitem"
      tabIndex={0}
      data-step-index={index}
      className={`song-step-card${selected ? ' selected' : ''}${playing ? ' playing' : ''}${dragging ? ' dragging' : ''}${dropTarget ? ' drop-target' : ''}${missing ? ' missing' : ''}`}
      onPointerDown={onPointerDown}
      onContextMenu={onContextMenu}
    >
      <div className="song-step-top">
        <span>STEP {index + 1}</span>
        <span className="song-step-grip" aria-hidden>⋮⋮</span>
      </div>
      <div className="song-step-name">{name}</div>
      <div className="song-step-math">
        {missing ? 'Missing sequence' : `${bars} bars × ${repeats}`}
      </div>
      <div className="song-step-meta">
        {tempoBpm > 0 ? `${tempoBpm} BPM` : `Transport (${Math.round(transportBpm ?? 120)} BPM)`}
      </div>
      {children}
    </div>
  );
}

export function KitArrangeLane({
  dimmed,
  selected,
  controls,
  blocks,
}: {
  dimmed?: boolean;
  selected?: boolean;
  controls: ReactNode;
  blocks: ReactNode;
}) {
  return (
    <div className={`song-arr-lane${dimmed ? ' dimmed' : ''}${selected ? ' selected' : ''}`}>
      <div className="song-arr-ctl">{controls}</div>
      <div className="song-arr-blocks">{blocks}</div>
    </div>
  );
}

export function KitArrangeBlock({
  widthPct,
  selected,
  dimmed,
  empty,
  ariaLabel,
  onClick,
  onContextMenu,
  onPointerDown,
  onPointerUp,
  onPointerLeave,
  children,
}: {
  widthPct: number;
  selected?: boolean;
  dimmed?: boolean;
  empty?: boolean;
  ariaLabel: string;
  onClick?: React.MouseEventHandler<HTMLDivElement>;
  onContextMenu?: React.MouseEventHandler<HTMLDivElement>;
  onPointerDown?: React.PointerEventHandler<HTMLDivElement>;
  onPointerUp?: React.PointerEventHandler<HTMLDivElement>;
  onPointerLeave?: React.PointerEventHandler<HTMLDivElement>;
  children?: ReactNode;
}) {
  return (
    <div
      role="button"
      tabIndex={0}
      aria-label={ariaLabel}
      className={`song-arr-block${selected ? ' sel' : ''}${dimmed ? ' cell-dimmed' : ''}${empty ? ' empty' : ''}`}
      style={{ width: `${widthPct}%` }}
      onClick={onClick}
      onContextMenu={onContextMenu}
      onPointerDown={onPointerDown}
      onPointerUp={onPointerUp}
      onPointerLeave={onPointerLeave}
    >
      {children}
    </div>
  );
}

export function KitLoopBrace({
  leftPx,
  widthPx,
  label,
  className = '',
  onBodyPointerDown,
  onStartHandlePointerDown,
  onEndHandlePointerDown,
}: {
  leftPx: number;
  widthPx: number;
  label: string;
  className?: string;
  onBodyPointerDown?: React.PointerEventHandler<HTMLDivElement>;
  onStartHandlePointerDown: React.PointerEventHandler<HTMLDivElement>;
  onEndHandlePointerDown: React.PointerEventHandler<HTMLDivElement>;
}) {
  return (
    <div
      className={`song-brace${className ? ` ${className}` : ''}`}
      style={{ left: `${leftPx}px`, width: `${widthPx}px`, cursor: onBodyPointerDown ? 'grab' : undefined }}
      title={onBodyPointerDown ? 'Drag to move loop brace' : undefined}
      onPointerDown={onBodyPointerDown}
    >
      {label ? <span>{label}</span> : null}
      <div
        className="song-brace-handle start"
        title="Drag loop brace start"
        onPointerDown={onStartHandlePointerDown}
      />
      <div
        className="song-brace-handle end"
        title="Drag loop brace length"
        onPointerDown={onEndHandlePointerDown}
      />
    </div>
  );
}

export function KitPlayhead({ leftPx }: { leftPx: number }) {
  return <div className="song-playhead" style={{ left: `${leftPx}px` }} aria-hidden />;
}

export function KitTimelineRuler({ children }: { children: ReactNode }) {
  return <div className="song-ruler">{children}</div>;
}

export function KitMeter({ level, label }: { level: number; label?: string }) {
  const pct = Math.max(0, Math.min(100, Math.round(level * 100)));
  return (
    <div className="kit-meter" aria-label={label ?? 'Meter'}>
      <div className="kit-meter-fill" style={{ width: `${pct}%` }} />
    </div>
  );
}

export function KitListRow({ children, className = '' }: { children: ReactNode; className?: string }) {
  return <li className={`kit-list-row ${className}`.trim()}>{children}</li>;
}

export function KitFolderRow({ children, onClick }: { children: ReactNode; onClick: () => void }) {
  return (
    <button type="button" className="tree-row" onClick={onClick}>
      {children}
    </button>
  );
}

export function KitTabButton({ active, onClick, children }: { active: boolean; onClick: () => void; children: ReactNode }) {
  return (
    <button type="button" className={`tab${active ? ' active' : ''}`} onClick={onClick}>
      {children}
    </button>
  );
}

export function KitMuteCell({
  muted,
  onClick,
  children,
}: {
  muted?: boolean;
  onClick: () => void;
  children: ReactNode;
}) {
  return (
    <KitButton variant="toggle" active={muted} onClick={onClick}>
      {children}
    </KitButton>
  );
}

export function KitTrackSwitch({
  onPrev,
  onNext,
  children,
}: {
  onPrev: () => void;
  onNext: () => void;
  children: ReactNode;
}) {
  return (
    <div className="row wrap track-switch">
      <KitButton onClick={onPrev} aria-label="Previous track">← Prev</KitButton>
      {children}
      <KitButton onClick={onNext} aria-label="Next track">Next →</KitButton>
    </div>
  );
}

export function KitConfigBox({ children }: { children: ReactNode }) {
  return <pre className="config-snippet">{children}</pre>;
}

export function KitSequenceFlash({ text }: { text: string | null }) {
  if (!text) return null;
  return <div className="sequence-flash" role="status" aria-live="polite">{text}</div>;
}

export function KitDisconnectedScreen({
  title,
  message,
  onConnect,
}: {
  title: string;
  message: string;
  onConnect: () => void;
}) {
  return (
    <div className="app disconnected-app">
      <div className="disconnected-screen">
        <strong>{title}</strong>
        <p className="muted">{message}</p>
        <KitButton variant="connect" onClick={onConnect}>Connect</KitButton>
      </div>
    </div>
  );
}
