import { DEFAULT_TRACK_COLOR, trackGradientColor } from '../palette';
import type { SequenceInfo, SongStep, Track } from '../types';

export interface LaneStepSpan {
  step: SongStep;
  seq: SequenceInfo | undefined;
  seqBars: number;
  stepBars: number;
  startBar: number;
}

export interface LaneHit {
  stepId: number;
  repIdx: number;
  barFloat: number;
  isCellMuted: boolean;
}

// Plain gradient cells only (no waveform/velocity bars).
export function ArrangeLaneCells({
  track,
  partKey,
  projectTrackIdx,
  midiNote,
  rowColor,
  rowMuted,
  dimByOtherSolo,
  stepSpans,
  totalBars,
  pxPerBar,
  selectedStepId,
  playingStepId,
  onSelectCell,
  onDoubleClickCell,
  onCellContextMenu,
  onCellLongPressStart,
  onCellLongPressEnd,
}: {
  track: Track;
  partKey?: string;
  projectTrackIdx?: number;
  midiNote?: number;
  rowColor?: string;
  rowMuted?: boolean;
  dimByOtherSolo?: boolean;
  stepSpans: LaneStepSpan[];
  totalBars: number;
  pxPerBar: number;
  selectedStepId: number | undefined;
  playingStepId: number | undefined;
  onSelectCell: (hit: LaneHit) => void;
  onDoubleClickCell?: (hit: LaneHit) => void;
  onCellContextMenu: (x: number, y: number, hit: LaneHit) => void;
  onCellLongPressStart: (x: number, y: number, hit: LaneHit) => void;
  onCellLongPressEnd: () => void;
}) {
  const laneWidthPx = Math.max(1, Math.round(totalBars * pxPerBar));
  const colorSlot = partKey ? (((Number(partKey.split(':')[2]) || 1) - 1) % 16) + 1 : track.id;
  const baseColor = trackGradientColor(rowColor || track.color || DEFAULT_TRACK_COLOR, colorSlot);

  const isCellMutedForStep = (st: SongStep) => {
    if (partKey) return Boolean(st.cellPartMutes?.includes(partKey));
    return st.cellMutes.includes(track.id);
  };

  const stepHasPartNotes = (seq: SequenceInfo) => {
    if (partKey && projectTrackIdx !== undefined && midiNote !== undefined) {
      const used = seq.projectTrackUsedNotes?.[projectTrackIdx];
      if (used) return used.includes(midiNote);
      return false;
    }
    const notes = seq.trackNotes[track.id];
    return Boolean(notes && notes.length > 0);
  };

  const hitAt = (clientX: number, el: HTMLDivElement): LaneHit | null => {
    const rect = el.getBoundingClientRect();
    const localX = clientX - rect.left;
    if (localX < 0 || totalBars <= 0 || pxPerBar <= 0) return null;
    const barFloat = localX / pxPerBar;
    for (const sp of stepSpans) {
      if (!sp.seq || sp.seqBars <= 0) continue;
      if (barFloat >= sp.startBar && barFloat < sp.startBar + sp.stepBars) {
        const repIdx = Math.min(sp.step.repeats - 1, Math.floor((barFloat - sp.startBar) / sp.seqBars));
        return {
          stepId: sp.step.id,
          repIdx,
          barFloat,
          isCellMuted: isCellMutedForStep(sp.step),
        };
      }
    }
    return null;
  };

  return (
    <div
      className="song-lane-cells"
      style={{ width: `${laneWidthPx}px`, height: '34px', position: 'relative' }}
      onClick={(e) => {
        const hit = hitAt(e.clientX, e.currentTarget);
        if (hit) onSelectCell(hit);
      }}
      onDoubleClick={(e) => {
        if (!onDoubleClickCell) return;
        const hit = hitAt(e.clientX, e.currentTarget);
        if (hit) onDoubleClickCell(hit);
      }}
      onContextMenu={(e) => {
        const hit = hitAt(e.clientX, e.currentTarget);
        if (!hit) return;
        e.preventDefault();
        e.stopPropagation();
        onCellContextMenu(e.clientX, e.clientY, hit);
      }}
      onPointerDown={(e) => {
        if (e.pointerType !== 'touch') return;
        const hit = hitAt(e.clientX, e.currentTarget);
        if (hit) onCellLongPressStart(e.clientX, e.clientY, hit);
      }}
      onPointerUp={onCellLongPressEnd}
      onPointerLeave={onCellLongPressEnd}
    >
      {stepSpans.map((sp) => {
        if (!sp.seq || sp.seqBars <= 0) return null;
        if (!stepHasPartNotes(sp.seq)) return null;
        const ownCellMuted = isCellMutedForStep(sp.step);
        const isEffectiveMuted = dimByOtherSolo
          ? true
          : (rowMuted !== undefined ? (rowMuted || ownCellMuted) : (track.mute || ownCellMuted));
        // Decision 5 / Item 13: step column colour is base gradient (Track 1 brightest),
        // overridden by exact Cell colour only; Step color change never wipes Cell colour.
        const cellHex = partKey ? sp.step.cellPartColors?.[partKey] : undefined;
        const stepBase = sp.step.color || rowColor || track.color || DEFAULT_TRACK_COLOR;
        const cellBg = cellHex
          ? trackGradientColor(cellHex, colorSlot)
          : trackGradientColor(stepBase, colorSlot);
        void baseColor;
        const isSel = selectedStepId === sp.step.id;
        const isPlaying = playingStepId === sp.step.id;
        return Array.from({ length: sp.step.repeats }, (_, r) => {
          const repStartBar = sp.startBar + r * sp.seqBars;
          const leftPx = Math.round(repStartBar * pxPerBar) + 1;
          const widthPx = Math.max(2, Math.round(sp.seqBars * pxPerBar) - 2);
          return (
            <div
              key={`${sp.step.id}-${r}`}
              aria-hidden
              className={`song-lane-cell${isEffectiveMuted ? ' muted' : ''}${isSel ? ' sel' : ''}${isPlaying ? ' playing' : ''}`}
              style={{
                position: 'absolute',
                left: `${leftPx}px`,
                width: `${widthPx}px`,
                top: '3px',
                height: '28px',
                background: isEffectiveMuted ? undefined : cellBg,
              }}
            />
          );
        });
      })}
    </div>
  );
}
