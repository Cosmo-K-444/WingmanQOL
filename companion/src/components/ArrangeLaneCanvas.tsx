import { useEffect, useMemo, useRef, useState } from 'react';
import { fetchArrangePeaks } from '../api';
import { DEFAULT_TRACK_COLOR, trackGradientColor } from '../palette';
import type { SequenceInfo, SequenceNote, SongStep, Track } from '../types';

export const ARRANGE_PEAKS_PER_SAMPLE = 256;
export const ARRANGE_MAX_CACHED_SAMPLES = 128;
export const ARRANGE_MAX_QUEUE_DEPTH = 64;
export const ARRANGE_MAX_REDRAWS_PER_SEC = 30;
export const ARRANGE_MAX_SEGMENTS_PER_LANE = 2048;

interface CachedPeak {
  status: 'ready' | 'pending' | 'missing' | 'unreadable';
  peaks: Uint8Array;
  requestedAt: number;
}

// Peak cache lives strictly outside Zustand state, undo history, and sidecar payloads.
const peakCache = new Map<string, CachedPeak>();
let activeProjectKey = '';
let pendingCount = 0;

function resetPeakCacheForProject(projectKey: string) {
  if (projectKey !== activeProjectKey) {
    activeProjectKey = projectKey;
    peakCache.clear();
    pendingCount = 0;
  }
}

function evictPeakCacheIfNeeded() {
  while (peakCache.size >= ARRANGE_MAX_CACHED_SAMPLES) {
    const oldest = peakCache.keys().next().value;
    if (oldest === undefined) break;
    peakCache.delete(oldest);
  }
}

// Simple fixed-resolution envelope cache per (projectKey, seqId, trackId).
// Reused across repeats without recomputing per repeat.
const envelopeCache = new Map<string, SequenceNote[]>();

export function useArrangePeakFetcher(
  baseUrl: string,
  projectKey: string,
  tracks: Track[],
  sequences: SequenceInfo[],
  usedSeqIds: Set<number>,
): number {
  const [version, setVersion] = useState(0);
  const timerRef = useRef<number | null>(null);
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      if (timerRef.current !== null) window.clearTimeout(timerRef.current);
    };
  }, []);

  useEffect(() => {
    resetPeakCacheForProject(projectKey);
    envelopeCache.clear();
    if (!baseUrl) return;

    const needed = new Set<string>();
    for (const seq of sequences) {
      if (!usedSeqIds.has(seq.id)) continue;
      for (const tr of tracks) {
        const notes = seq.trackNotes[tr.id];
        if (!notes || notes.length === 0) continue;
        for (const n of notes) {
          const p = tr.noteSamples[n.pitch] || tr.sample;
          if (p) needed.add(p);
        }
      }
    }

    const requestKey = activeProjectKey;
    const toFetch: string[] = [];
    for (const p of needed) {
      const existing = peakCache.get(p);
      if (!existing) {
        toFetch.push(p);
      } else if (existing.status === 'pending' && Date.now() - existing.requestedAt > 1200) {
        toFetch.push(p);
      }
    }
    if (toFetch.length === 0) return;

    let cancelled = false;
    let sawPending = false;
    const queue = toFetch.slice(0, ARRANGE_MAX_QUEUE_DEPTH);

    const run = async () => {
      for (const relPath of queue) {
        if (cancelled || activeProjectKey !== requestKey) return;
        if (pendingCount >= ARRANGE_MAX_QUEUE_DEPTH) {
          sawPending = true;
          break;
        }
        evictPeakCacheIfNeeded();
        peakCache.set(relPath, {
          status: 'pending',
          peaks: new Uint8Array(0),
          requestedAt: Date.now(),
        });
        pendingCount++;
        try {
          const res = await fetchArrangePeaks(baseUrl, relPath);
          if (cancelled || activeProjectKey !== requestKey) return;
          if (res.status === 'ready' && Array.isArray(res.peaks) && res.peaks.length > 0) {
            const arr = new Uint8Array(Math.min(ARRANGE_PEAKS_PER_SAMPLE, res.peaks.length));
            for (let i = 0; i < arr.length; i++) arr[i] = Math.max(0, Math.min(255, res.peaks[i] | 0));
            peakCache.set(relPath, { status: 'ready', peaks: arr, requestedAt: Date.now() });
            if (mountedRef.current) setVersion((v) => v + 1);
          } else if (res.status === 'pending') {
            sawPending = true;
          } else {
            peakCache.set(relPath, {
              status: res.status === 'missing' ? 'missing' : 'unreadable',
              peaks: new Uint8Array(0),
              requestedAt: Date.now(),
            });
          }
        } catch {
          if (cancelled || activeProjectKey !== requestKey) return;
          peakCache.set(relPath, { status: 'unreadable', peaks: new Uint8Array(0), requestedAt: Date.now() });
        } finally {
          pendingCount = Math.max(0, pendingCount - 1);
        }
      }
      if (sawPending && !cancelled && mountedRef.current && activeProjectKey === requestKey) {
        if (timerRef.current !== null) window.clearTimeout(timerRef.current);
        timerRef.current = window.setTimeout(() => {
          if (mountedRef.current && activeProjectKey === requestKey) {
            setVersion((v) => v + 1);
          }
        }, 1200);
      }
    };
    void run();

    return () => {
      cancelled = true;
    };
  }, [baseUrl, projectKey, tracks, sequences, usedSeqIds, version]);

  return version;
}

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

function getNotesEnvelope(projectKey: string, seq: SequenceInfo | undefined, trackId: number): SequenceNote[] {
  if (!seq) return [];
  const key = `${projectKey}:${seq.id}:${trackId}`;
  const cached = envelopeCache.get(key);
  if (cached) return cached;
  const raw = seq.trackNotes[trackId] ?? [];
  const sorted = raw.length > 0 ? [...raw].sort((a, b) => a.startTick - b.startTick) : raw;
  envelopeCache.set(key, sorted);
  return sorted;
}

export function ArrangeLaneCanvas({
  projectKey,
  track,
  stepSpans,
  totalBars,
  pxPerBar,
  scrollLeft,
  viewportWidth,
  selectedStepId,
  playingStepId,
  peakVersion,
  onSelectCell,
  onCellContextMenu,
  onCellLongPressStart,
  onCellLongPressEnd,
}: {
  projectKey: string;
  track: Track;
  stepSpans: LaneStepSpan[];
  totalBars: number;
  pxPerBar: number;
  scrollLeft: number;
  viewportWidth: number;
  selectedStepId: number | undefined;
  playingStepId: number | undefined;
  peakVersion: number;
  onSelectCell: (hit: LaneHit) => void;
  onCellContextMenu: (x: number, y: number, hit: LaneHit) => void;
  onCellLongPressStart: (x: number, y: number, hit: LaneHit) => void;
  onCellLongPressEnd: () => void;
}) {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const lastDrawMsRef = useRef(0);
  const rafRef = useRef<number | null>(null);

  const laneWidthPx = Math.max(1, Math.round(totalBars * pxPerBar));
  const visStartBar = Math.max(0, scrollLeft / Math.max(1, pxPerBar) - 1);
  const visEndBar = Math.min(
    Math.max(0, totalBars),
    (scrollLeft + Math.max(300, viewportWidth)) / Math.max(1, pxPerBar) + 1,
  );
  const canvasX = Math.floor(visStartBar * pxPerBar);
  const canvasW = Math.max(1, Math.ceil((visEndBar - visStartBar) * pxPerBar));
  const canvasH = 34;

  const baseColor = useMemo(
    () => trackGradientColor(track.color || DEFAULT_TRACK_COLOR, track.id),
    [track.color, track.id],
  );

  useEffect(() => {
    const draw = () => {
      const canvas = canvasRef.current;
      if (!canvas) return;
      const dpr = Math.min(2, window.devicePixelRatio || 1);
      const targetW = Math.max(1, Math.round(canvasW * dpr));
      const targetH = Math.max(1, Math.round(canvasH * dpr));
      if (canvas.width !== targetW || canvas.height !== targetH) {
        canvas.width = targetW;
        canvas.height = targetH;
      }
      const ctx = canvas.getContext('2d');
      if (!ctx) return;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.clearRect(0, 0, canvasW, canvasH);
      if (totalBars <= 0) return;

      let segmentsDrawn = 0;
      const maxSegs = ARRANGE_MAX_SEGMENTS_PER_LANE;

      for (const sp of stepSpans) {
        if (!sp.seq || sp.seqBars <= 0) continue;
        const notes = getNotesEnvelope(projectKey, sp.seq, track.id);
        if (notes.length === 0) continue; // empty cell stays transparent
        const isCellMuted = track.mute || sp.step.cellMutes.includes(track.id);
        const isSel = selectedStepId === sp.step.id;
        const isPlaying = playingStepId === sp.step.id;
        const totalTicks = Math.max(1, sp.seqBars * 16 * 24);

        for (let r = 0; r < sp.step.repeats; r++) {
          const repStartBar = sp.startBar + r * sp.seqBars;
          const repEndBar = repStartBar + sp.seqBars;
          if (repEndBar < visStartBar || repStartBar > visEndBar) continue;

          const x0 = repStartBar * pxPerBar - canvasX + 1;
          const bw = Math.max(2, sp.seqBars * pxPerBar - 2);
          const y0 = 3;
          const bh = canvasH - 6;

          ctx.save();
          ctx.beginPath();
          ctx.rect(x0, y0, bw, bh);
          ctx.clip();

          if (isCellMuted) {
            // Unmistakably distinct from dimmest Track 16 (55% brightness).
            ctx.fillStyle = 'rgba(20, 22, 28, 0.92)';
            ctx.fillRect(x0, y0, bw, bh);
            ctx.strokeStyle = 'rgba(130, 136, 152, 0.75)';
            ctx.setLineDash([4, 3]);
            ctx.lineWidth = 1;
            ctx.strokeRect(x0 + 0.5, y0 + 0.5, Math.max(1, bw - 1), bh - 1);
            ctx.setLineDash([]);
          } else {
            ctx.fillStyle = baseColor;
            ctx.fillRect(x0, y0, bw, bh);
            if (isPlaying) {
              ctx.strokeStyle = '#2ecc71';
              ctx.lineWidth = 2;
              ctx.strokeRect(x0 + 1, y0 + 1, Math.max(1, bw - 2), bh - 2);
            } else if (isSel) {
              ctx.strokeStyle = '#FFFFFF';
              ctx.lineWidth = 1.5;
              ctx.strokeRect(x0 + 0.75, y0 + 0.75, Math.max(1, bw - 1.5), bh - 1.5);
            }
          }

          // Hybrid cell visual: real sample waveform peaks at note positions when cached;
          // velocity bars (fixed 0..1 scale) as distinct fallback.
          ctx.fillStyle = isCellMuted ? 'rgba(180, 188, 204, 0.45)' : 'rgba(255, 255, 255, 0.86)';
          const midY = y0 + bh / 2;
          const halfH = Math.max(4, bh * 0.44);
          const barMaxH = Math.max(4, bh - 4);
          const noteStride = notes.length > 0 ? Math.max(1, Math.ceil(notes.length / Math.max(1, maxSegs - segmentsDrawn))) : 1;

          for (let ni = 0; ni < notes.length && segmentsDrawn < maxSegs; ni += noteStride) {
            const n = notes[ni];
            const nx = x0 + (n.startTick / totalTicks) * bw;
            if (nx < -16 || nx > canvasW + 16) continue;
            const vel = Math.max(0.05, Math.min(1, n.velocity > 1 ? n.velocity / 127 : n.velocity));
            const sPath = track.noteSamples[n.pitch] || track.sample;
            const cached = sPath ? peakCache.get(sPath) : undefined;

            if (cached && cached.status === 'ready' && cached.peaks.length > 0) {
              // Draw quantized real waveform peaks anchored at note start position.
              const noteW = Math.max(4, Math.min(bw * 0.35, (n.lengthTicks / totalTicks) * bw));
              const cols = Math.max(2, Math.min(24, Math.floor(noteW)));
              const pLen = cached.peaks.length;
              for (let c = 0; c < cols && segmentsDrawn < maxSegs; c++) {
                const pi = Math.min(pLen - 1, Math.floor((c / cols) * pLen));
                const amp = (cached.peaks[pi] / 255) * vel * halfH;
                const h = Math.max(1, amp * 2);
                ctx.fillRect(nx + c, midY - h / 2, 1, h);
                segmentsDrawn++;
              }
            } else {
              // Distinct velocity-bar fallback (velocity already normalised 0..1 — never / 127 again!).
              const h = Math.max(3, Math.round(vel * barMaxH));
              ctx.fillRect(Math.round(nx), y0 + bh - 2 - h, 2, h);
              segmentsDrawn++;
            }
          }
          ctx.restore();
        }
      }
    };

    const minFrameGapMs = 1000 / ARRANGE_MAX_REDRAWS_PER_SEC;
    const now = performance.now();
    const wait = minFrameGapMs - (now - lastDrawMsRef.current);
    if (wait <= 0) {
      lastDrawMsRef.current = now;
      draw();
    } else {
      if (rafRef.current !== null) window.cancelAnimationFrame(rafRef.current);
      rafRef.current = window.requestAnimationFrame(() => {
        lastDrawMsRef.current = performance.now();
        draw();
      });
    }
    return () => {
      if (rafRef.current !== null) window.cancelAnimationFrame(rafRef.current);
    };
  }, [
    projectKey, track, stepSpans, totalBars, pxPerBar, canvasX, canvasW,
    visStartBar, visEndBar, baseColor, selectedStepId, playingStepId, peakVersion,
  ]);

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
      className="song-lane-canvas-wrap"
      style={{ width: `${laneWidthPx}px`, height: `${canvasH}px`, position: 'relative' }}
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
      <canvas
        ref={canvasRef}
        style={{
          position: 'absolute',
          left: `${canvasX}px`,
          top: 0,
          width: `${canvasW}px`,
          height: `${canvasH}px`,
          display: 'block',
          pointerEvents: 'none',
        }}
      />
    </div>
  );
}
