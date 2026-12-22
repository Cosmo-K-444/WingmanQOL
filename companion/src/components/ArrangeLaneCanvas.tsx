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

// Plain gradient cells only. Waveform peaks and MIDI velocity bars were
// removed in 0.3.58: a non-empty cell is flat track-gradient colour
// (Track 1 full brightness to Track 16 at 55%), an empty cell is
// transparent, and muted / selected / playing stay distinct.
export function ArrangeLaneCells({
  track,
  stepSpans,
  totalBars,
  pxPerBar,
  selectedStepId,
  playingStepId,
  onSelectCell,
  onCellContextMenu,
  onCellLongPressStart,
  onCellLongPressEnd,
}: {
  track: Track;
  stepSpans: LaneStepSpan[];
  totalBars: number;
  pxPerBar: number;
  selectedStepId: number | undefined;
  playingStepId: number | undefined;
  onSelectCell: (hit: LaneHit) => void;
  onCellContextMenu: (x: number, y: number, hit: LaneHit) => void;
  onCellLongPressStart: (x: number, y: number, hit: LaneHit) => void;
  onCellLongPressEnd: () => void;
}) {
  const laneWidthPx = Math.max(1, Math.round(totalBars * pxPerBar));
  const baseColor = trackGradientColor(track.color || DEFAULT_TRACK_COLOR, track.id);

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
          isCellMuted: sp.step.cellMutes.includes(track.id),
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
        const notes = sp.seq.trackNotes[track.id];
        if (!notes || notes.length === 0) return null;
        const isCellMuted = track.mute || sp.step.cellMutes.includes(track.id);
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
              className={`song-lane-cell${isCellMuted ? ' muted' : ''}${isSel ? ' sel' : ''}${isPlaying ? ' playing' : ''}`}
              style={{
                position: 'absolute',
                left: `${leftPx}px`,
                width: `${widthPx}px`,
                top: '3px',
                height: '28px',
                background: isCellMuted ? undefined : baseColor,
              }}
            />
          );
        });
      })}
    </div>
  );
}
