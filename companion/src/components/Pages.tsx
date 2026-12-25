import { useEffect, useMemo, useRef, useState } from 'react';
import { COMPANION_VERSION, blackboxActions, blackboxPush, logControlClick, useStore } from '../store';
import {
  downloadFileBytes, fetchDebugBlackBox, inspectKitOrSxq, listFiles,
  probeSampleFile, requestSafeServiceRestart, scanExpansions, unpackXpn,
  uploadRawBytes, type UnitFileEntry,
} from '../api';
import { auditionSample, decodeAndEncodeWav } from '../audio';
import { NOTE_NAMES } from '../types';
import {
  KitArrangeLane,
  KitButton,
  KitCard,
  KitContextMenu,
  KitDialog,
  KitLoopBrace,
  type ContextMenuItem,
} from './kit';
import { ArrangeLaneCells } from './ArrangeLaneCanvas';
import { FileExplorerPanel } from './FileExplorer';
import { PalettePicker } from './PalettePicker';
import { DEFAULT_TRACK_COLOR, contrastTextColor } from '../palette';
import * as Timeline from '../vendor/daw-ui/react/timeline.parts';
import { musicalGrid } from '../vendor/daw-ui/core/grid';

const recObj = (v: unknown): Record<string, unknown> =>
  (v && typeof v === 'object' && !Array.isArray(v) ? (v as Record<string, unknown>) : {});

const DEFAULT_SONG_CTL_WIDTH = 264;
const SONG_CTL_MIN_WIDTH = 190;
const SONG_CTL_MAX_WIDTH = 440;
const MISSING_CHIP_MIN_PX = 64;

function seqBracketLabel(seqId: number): string {
  const zero = Math.max(0, seqId - 1);
  const bank = String.fromCharCode(65 + Math.floor(zero / 16) % 8);
  const num = String((zero % 16) + 1).padStart(2, '0');
  return `Seq ${bank}${num}`;
}

export function SongPanel() {
  const state = useStore((s) => s.state);
  const addSongStepAtPlayhead = useStore((s) => s.addSongStepAtPlayhead);
  const duplicateSongStep = useStore((s) => s.duplicateSongStep);
  const removeSongStep = useStore((s) => s.removeSongStep);
  const moveSongStep = useStore((s) => s.moveSongStep);
  const clearSong = useStore((s) => s.clearSong);
  const playSongFromPlayhead = useStore((s) => s.playSongFromPlayhead);
  const stopSong = useStore((s) => s.stopSong);
  const stopAll = useStore((s) => s.stopAll);
  const unitUrl = useStore((s) => s.unitUrl);
  const selectSongStep = useStore((s) => s.selectSongStep);
  const toggleCellMute = useStore((s) => s.toggleCellMute);
  const updateSongStep = useStore((s) => s.updateSongStep);
  const setSongLoop = useStore((s) => s.setSongLoop);
  const seekSongPlayhead = useStore((s) => s.seekSongPlayhead);
  const setMutes = useStore((s) => s.setMutes);
  const setSolo = useStore((s) => s.setSolo);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  const selectProjectTrack = useStore((s) => s.selectProjectTrack);
  const selectSongPart = useStore((s) => s.selectSongPart);
  const setPartMute = useStore((s) => s.setPartMute);
  const setPartSolo = useStore((s) => s.setPartSolo);
  const setCellPartMute = useStore((s) => s.setCellPartMute);
  const setCellPartColor = useStore((s) => s.setCellPartColor);

  const [foldAll128, setFoldAll128] = useState(false);
  const [ctlWidth, setCtlWidth] = useState<number>(DEFAULT_SONG_CTL_WIDTH);
  const previewTimerRef = useRef<number | null>(null);
  const stopCellPreview = () => {
    if (previewTimerRef.current !== null) {
      window.clearTimeout(previewTimerRef.current);
      previewTimerRef.current = null;
    }
  };
  useEffect(() => () => stopCellPreview(), []);
  const [inlineMenuColor, setInlineMenuColor] = useState<
    | { kind: 'cell'; stepId: number; partKey: string; color: string }
    | { kind: 'step'; stepId: number; color: string }
    | null
  >(null);

  const song = state.song;
  const selected = song.find((x) => x.id === state.songSelected) ?? song[0];

  const { totalBars, stepSpans } = useMemo(() => {
    let offset = 0;
    const spans = song.map((step) => {
      const seq = state.sequences.find((q) => q.id === step.sequence);
      const isMissing = Boolean(step.missingSequence || !seq);
      const rawSeqBars = (!isMissing && seq) ? seq.bars : 0;
      const ov = step.overrideBars ?? 0;
      const seqBars = (!isMissing && rawSeqBars > 0 && ov > 0 && ov < rawSeqBars) ? ov : rawSeqBars;
      const stepBars = seqBars * step.repeats;
      const startBar = offset;
      offset += stepBars;
      return { step, seq, isMissing, seqBars, stepBars, startBar };
    });
    return { totalBars: offset, stepSpans: spans };
  }, [song, state.sequences]);

  const tracks = state.tracks.slice(0, 16);
  const musicalTracks = state.musicalTracks ?? [];
  const activeMusicalTrack = musicalTracks.find((m) => m.trackIndex === state.selectedProjectTrackIdx) ?? musicalTracks[0];
  const hasMusicalRows = Boolean(activeMusicalTrack);
  const anyPartSolo = (state.partSolos?.length ?? 0) > 0;
  const partRows = useMemo(() => {
    if (!activeMusicalTrack) return [];
    const usedSet = new Set(state.usedNotesByProjectTrack?.[activeMusicalTrack.trackIndex] ?? []);
    const mode = state.rowLabelMode ?? 'B';
    const out: {
      bank: string;
      pad: number;
      padIdx: number;
      midiNote: number;
      partKey: string;
      sampleName: string;
      bp: string;
      label: string;
      volume: number | null;
      muted: boolean;
      soloed: boolean;
      color: string;
    }[] = [];
    for (let bi = 0; bi < 8; bi++) {
      const bank = String.fromCharCode(65 + bi);
      for (let pad = 1; pad <= 16; pad++) {
        const padIdx = bi * 16 + (pad - 1);
        const midiNote = activeMusicalTrack.noteForPad[padIdx] ?? (36 + padIdx);
        if (!foldAll128 && !usedSet.has(midiNote)) continue;
        const partKey = `${activeMusicalTrack.trackIndex}:${bank}:${pad}`;
        const sampleName = activeMusicalTrack.sampleNameForNote[midiNote] ?? '';
        const bp = `${bank}${String(pad).padStart(2, '0')}`;
        const label = mode === 'A'
          ? (sampleName ? `${bp} ${sampleName}` : bp)
          : (sampleName ? `${sampleName} ${bp}` : bp);
        const rawVol = activeMusicalTrack.volumeForPad?.[padIdx];
        out.push({
          bank,
          pad,
          padIdx,
          midiNote,
          partKey,
          sampleName,
          bp,
          label,
          volume: typeof rawVol === 'number' && Number.isFinite(rawVol) ? rawVol : null,
          muted: Boolean(state.partMutes?.includes(partKey)),
          soloed: Boolean(state.partSolos?.includes(partKey)),
          color: state.partColors?.[partKey] || DEFAULT_TRACK_COLOR,
        });
      }
    }
    return out;
  }, [activeMusicalTrack, state.usedNotesByProjectTrack, state.rowLabelMode, state.partMutes, state.partSolos, state.partColors, foldAll128]);

  // Item 1: Companion zoom 1 to 64 bars across so >= 640 px/bar 16ths are reachable.
  const [barsAcross, setBarsAcross] = useState<number>(16);
  const scrollWrapRef = useRef<HTMLDivElement | null>(null);
  const [viewportWidth, setViewportWidth] = useState<number>(720);

  useEffect(() => {
    const el = scrollWrapRef.current;
    if (!el) return;
    const update = () => {
      const w = Math.max(240, el.clientWidth - ctlWidth);
      setViewportWidth(w);
    };
    update();
    const ro = new ResizeObserver(update);
    ro.observe(el);
    return () => ro.disconnect();
  }, []);

  const pxPerBar = Math.max(6, viewportWidth / Math.max(1, Math.min(64, barsAcross)));
  const timelineWidthPx = Math.max(1, Math.round(totalBars * pxPerBar));
  // Item 1: divisions: 4 enables 16th-note subdivisions; label thresholds + width guard prevent overlap.
  const timelineGrid = useMemo(() => musicalGrid({ bpm: 60, beatsPerBar: 4, divisions: 4 }), []);
  const maxBarChars = String(Math.max(1, totalBars)).length;
  const labelW16 = (maxBarChars + 4) * 6.5;
  const labelWBeat = (maxBarChars + 2) * 6.5;
  const show16thLabels = pxPerBar >= 640 && (pxPerBar / 16) >= (labelW16 + 8);
  const showBeatLabels = !show16thLabels && pxPerBar >= 120 && (pxPerBar / 4) >= (labelWBeat + 8);
  const rulerSpacing = show16thLabels
    ? pxPerBar / 16
    : showBeatLabels
      ? pxPerBar / 4
      : Math.max(24, pxPerBar);


  // Context menu state (step menu OR arrange cell menu)
  const [menu, setMenu] = useState<{ x: number; y: number; items: ContextMenuItem[] } | null>(null);
  const [clearConfirmOpen, setClearConfirmOpen] = useState(false);
  useEffect(() => {
    if (!menu) return;
    const close = () => setMenu(null);
    window.addEventListener('click', close);
    window.addEventListener('blur', close);
    return () => {
      window.removeEventListener('click', close);
      window.removeEventListener('blur', close);
    };
  }, [menu]);

  // Timeline chip drag-and-drop: active after 6px, full chip copy follows pointer, original dimmed.
  const [dragState, setDragState] = useState<{
    stepId: number;
    label: string;
    barsText: string;
    bg: string;
    fg: string;
    width: number;
    height: number;
    startX: number;
    startY: number;
    curX: number;
    curY: number;
    active: boolean;
    overIdx: number | null;
  } | null>(null);
  const longPressTimer = useRef<number | null>(null);
  const clearLongPress = () => {
    if (longPressTimer.current !== null) {
      window.clearTimeout(longPressTimer.current);
      longPressTimer.current = null;
    }
  };

  useEffect(() => {
    if (!dragState) return;
    const onMove = (e: PointerEvent) => {
      const dx = e.clientX - dragState.startX;
      const dy = e.clientY - dragState.startY;
      const dist = Math.hypot(dx, dy);
      if (dist >= 6) clearLongPress();
      const active = dragState.active || dist >= 6;
      let overIdx = dragState.overIdx;
      if (active) {
        const el = document.elementFromPoint(e.clientX, e.clientY)?.closest('[data-step-index]') as HTMLElement | null;
        overIdx = el && el.dataset.stepIndex !== undefined ? Number(el.dataset.stepIndex) : null;
      }
      setDragState((prev) => (prev ? { ...prev, curX: e.clientX, curY: e.clientY, active, overIdx } : null));
    };
    const onUp = () => {
      clearLongPress();
      if (dragState.active && dragState.overIdx !== null && dragState.overIdx >= 0 && dragState.overIdx < song.length) {
        moveSongStep(dragState.stepId, dragState.overIdx);
      } else if (!dragState.active) {
        // Chip click selects step only — does NOT move playhead.
        selectSongStep(dragState.stepId);
      }
      setDragState(null);
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    window.addEventListener('pointercancel', onUp);
    return () => {
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', onUp);
      window.removeEventListener('pointercancel', onUp);
    };
  }, [dragState, moveSongStep, selectSongStep, song.length]);

  const openStepMenu = (x: number, y: number, stepId?: number) => {
    const targetId = stepId ?? selected?.id;
    if (stepId !== undefined) selectSongStep(stepId);
    const targetStep = song.find((s) => s.id === targetId);
    const hasStep = Boolean(targetStep);
    setInlineMenuColor(targetStep ? { kind: 'step', stepId: targetStep.id, color: targetStep.color || DEFAULT_TRACK_COLOR } : null);
    setMenu({
      x,
      y,
      items: [
        { label: 'Add', onSelect: () => addSongStepAtPlayhead() },
        {
          label: 'Override bars…',
          disabled: !targetStep,
          onSelect: () => {
            if (!targetStep) return;
            const seq = state.sequences.find((q) => q.id === targetStep.sequence);
            const maxBars = seq?.bars ?? 64;
            const raw = window.prompt(
              `Shorten step bars (0 = full ${maxBars} bars, 1..${maxBars} = truncated):`,
              String(targetStep.overrideBars ?? 0),
            );
            if (raw === null) return;
            const val = Math.max(0, Math.min(maxBars, Math.round(Number(raw) || 0)));
            updateSongStep(targetStep.id, { overrideBars: val });
          },
        },
        { label: 'Delete', disabled: !hasStep, onSelect: () => { if (targetId !== undefined) removeSongStep(targetId); } },
        { label: 'Duplicate', disabled: !hasStep, onSelect: () => { if (targetId !== undefined) duplicateSongStep(targetId); } },
        {
          label: 'Clear All',
          danger: true,
          disabled: song.length === 0,
          onSelect: () => setClearConfirmOpen(true),
        },
      ],
    });
  };

  const openCellMenu = (x: number, y: number, stepId: number, trackId: number, isCellMuted: boolean, partKey?: string, curColor?: string) => {
    const items: ContextMenuItem[] = [];
    if (partKey) {
      setInlineMenuColor({ kind: 'cell', stepId, partKey, color: curColor || DEFAULT_TRACK_COLOR });
      items.push({
        label: isCellMuted ? 'Unmute cell' : 'Mute cell',
        onSelect: () => setCellPartMute(stepId, partKey, !isCellMuted),
      });
    } else {
      setInlineMenuColor(null);
      items.push({
        label: isCellMuted ? 'Unmute cell' : 'Mute cell',
        onSelect: () => toggleCellMute(stepId, trackId),
      });
    }
    setMenu({ x, y, items });
  };

  // Loop brace drag state (editable even when Loop is off).
  const braceTrackRef = useRef<HTMLDivElement | null>(null);
  const [braceDraft, setBraceDraft] = useState<{ start: number; length: number } | null>(null);
  const effectiveBraceStart = totalBars > 0 ? Math.min(braceDraft?.start ?? state.songBraceStartBar, Math.max(0, totalBars - 1)) : 0;
  const rawBraceLen = braceDraft?.length ?? state.songBraceLengthBars;
  const effectiveBraceLen = totalBars > 0
    ? (rawBraceLen > 0 ? Math.min(rawBraceLen, totalBars - effectiveBraceStart) : totalBars - effectiveBraceStart)
    : 0;
  const braceLeftPx = Math.round(effectiveBraceStart * pxPerBar);
  const braceWidthPx = Math.max(2, Math.round(effectiveBraceLen * pxPerBar));
  // Exact snap targets: every step start/end plus every bar boundary.
  const snapBoundaries = useMemo(() => {
    const pts = new Set<number>();
    for (let b = 0; b <= totalBars; b++) pts.add(b);
    for (const sp of stepSpans) { pts.add(sp.startBar); pts.add(sp.startBar + sp.stepBars); }
    return [...pts].sort((a, b) => a - b);
  }, [totalBars, stepSpans]);
  const snapToBoundary = (barFloat: number) => {
    let best = Math.round(barFloat);
    let bestDist = Math.abs(barFloat - best);
    for (const pt of snapBoundaries) {
      const d = Math.abs(barFloat - pt);
      if (d < bestDist) { best = pt; bestDist = d; }
    }
    return best;
  };

  const startBraceDrag = (edge: 'start' | 'end' | 'move') => (e: React.PointerEvent<HTMLDivElement>) => {
    if (totalBars <= 0) return;
    e.preventDefault();
    e.stopPropagation();
    const captureEl = e.currentTarget;
    const pointerId = e.pointerId;
    try { captureEl.setPointerCapture(pointerId); } catch { /* ignore unsupported capture */ }
    const start0 = effectiveBraceStart;
    const len0 = effectiveBraceLen;
    const end0 = start0 + len0;
    const grabX0 = e.clientX;
    const onMove = (ev: PointerEvent) => {
      const el = braceTrackRef.current;
      if (!el) return;
      const rect = el.getBoundingClientRect();
      if (edge === 'move') {
        const deltaBars = pxPerBar > 0 ? (ev.clientX - grabX0) / pxPerBar : 0;
        const maxStart = Math.max(0, totalBars - len0);
        const nextStart = Math.max(0, Math.min(maxStart, snapToBoundary(start0 + deltaBars)));
        setBraceDraft({ start: nextStart, length: len0 });
        return;
      }
      const barFloat = pxPerBar > 0 ? Math.max(0, Math.min(totalBars, (ev.clientX - rect.left) / pxPerBar)) : 0;
      const bar = snapToBoundary(barFloat);
      if (edge === 'start') {
        const nextStart = Math.max(0, Math.min(end0 - 1, bar));
        setBraceDraft({ start: nextStart, length: end0 - nextStart });
      } else {
        const nextEnd = Math.max(start0 + 1, Math.min(totalBars, bar));
        setBraceDraft({ start: start0, length: nextEnd - start0 });
      }
    };
    const onUp = () => {
      try { captureEl.releasePointerCapture(pointerId); } catch { /* already released */ }
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', onUp);
      window.removeEventListener('pointercancel', onUp);
      setBraceDraft((cur) => {
        if (cur) setSongLoop({ braceStartBar: cur.start, braceLengthBars: cur.length });
        return null;
      });
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    window.addEventListener('pointercancel', onUp);
  };

  const startCtlResize = (e: React.PointerEvent<HTMLDivElement>) => {
    e.preventDefault();
    e.stopPropagation();
    const x0 = e.clientX;
    const w0 = ctlWidth;
    const onMove = (ev: PointerEvent) => {
      const next = Math.max(SONG_CTL_MIN_WIDTH, Math.min(SONG_CTL_MAX_WIDTH, Math.round(w0 + (ev.clientX - x0))));
      setCtlWidth(next);
    };
    const onUp = () => {
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', onUp);
      window.removeEventListener('pointercancel', onUp);
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    window.addEventListener('pointercancel', onUp);
  };

  // Smooth live playhead position synced with service songPlayheadPos.
  // Separate overlay element so playback never redraws waveform canvases!
  const [displayBar, setDisplayBar] = useState<number>(state.songPlayheadPos);
  const displayBarRef = useRef<number>(state.songPlayheadPos);
  const prevPlayingRef = useRef<boolean>(state.songPlaying);
  const prevProjectRef = useRef<string | undefined>(state.loadedProjectPath);
  useEffect(() => {
    const target = state.songPlayheadPos;
    const justToggled = prevPlayingRef.current !== state.songPlaying;
    const projectChanged = prevProjectRef.current !== state.loadedProjectPath;
    prevPlayingRef.current = state.songPlaying;
    prevProjectRef.current = state.loadedProjectPath;
    const drift = Math.abs(target - displayBarRef.current);
    if (!state.songPlaying || justToggled || projectChanged || drift > 0.35) {
      displayBarRef.current = target;
      setDisplayBar(target);
    } else {
      displayBarRef.current = displayBarRef.current + (target - displayBarRef.current) * 0.2;
    }
  }, [state.songPlayheadPos, state.songPlayheadBar, state.songPlaying, state.loadedProjectPath]);

  useEffect(() => {
    if (!state.songPlaying || totalBars <= 0) return;
    let raf = 0;
    let prev = performance.now();
    const tick = (now: number) => {
      const dt = Math.min(0.1, (now - prev) / 1000);
      prev = now;
      const cur = displayBarRef.current;
      const activeSpan = stepSpans.find((sp) => !sp.isMissing && cur >= sp.startBar && cur < sp.startBar + sp.stepBars) ?? stepSpans[0];
      const activeBpm = (activeSpan && activeSpan.step.tempoBpm > 0)
        ? activeSpan.step.tempoBpm
        : state.transport.bpm;
      let next = cur + (dt * Math.max(20, activeBpm)) / 240;
      const loopStart = effectiveBraceStart;
      const loopEnd = effectiveBraceStart + effectiveBraceLen;
      const startedInsideBrace = cur >= loopStart && cur < loopEnd;
      if (startedInsideBrace && loopEnd > loopStart && next >= loopEnd) {
        next = state.songLoopEnabled ? loopStart + ((next - loopEnd) % (loopEnd - loopStart)) : loopEnd;
      } else if (next >= totalBars) {
        next = state.songLoopEnabled ? loopStart : totalBars;
      }
      displayBarRef.current = next;
      setDisplayBar(next);
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [state.songPlaying, state.transport.bpm, state.songLoopEnabled, totalBars, stepSpans, effectiveBraceStart, effectiveBraceLen]);

  // Ctrl+wheel zooms centred on playhead; plain wheel scrolls normally.
  const applyZoom = (nextBarsAcross: number) => {
    const clamped = Math.max(1, Math.min(64, Math.round(nextBarsAcross)));
    if (clamped === barsAcross) return;
    const el = scrollWrapRef.current;
    const playBar = displayBarRef.current;
    const nextPxPerBar = Math.max(6, viewportWidth / clamped);
    setBarsAcross(clamped);
    if (el) {
      const targetLeft = Math.max(0, playBar * nextPxPerBar - viewportWidth / 2);
      window.requestAnimationFrame(() => {
        el.scrollLeft = targetLeft;
      });
    }
  };

  const applyZoomRef = useRef(applyZoom);
  applyZoomRef.current = applyZoom;
  const barsAcrossRef = useRef(barsAcross);
  barsAcrossRef.current = barsAcross;
  useEffect(() => {
    const el = scrollWrapRef.current;
    if (!el) return;
    const onWheel = (e: WheelEvent) => {
      if (!e.ctrlKey) return;
      e.preventDefault();
      const delta = e.deltaY > 0 ? 2 : -2;
      applyZoomRef.current(barsAcrossRef.current + delta);
    };
    el.addEventListener('wheel', onWheel, { passive: false });
    return () => el.removeEventListener('wheel', onWheel);
  }, []);

  const noSongAndNoSeqs = song.length === 0 && state.sequences.length === 0;
  const activeKitName = activeMusicalTrack?.name || tracks[0]?.name || '';

  // 0.3.71 Item 3: Space bar toggles Song Arrange play/stop at current playhead.
  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.code !== 'Space' && e.key !== ' ') return;
      if (e.repeat || e.ctrlKey || e.metaKey || e.altKey) return;
      const target = e.target as HTMLElement | null;
      if (
        target &&
        (target.tagName === 'INPUT' ||
          target.tagName === 'TEXTAREA' ||
          target.tagName === 'SELECT' ||
          target.isContentEditable)
      ) {
        return;
      }
      e.preventDefault();
      if (noSongAndNoSeqs) return;
      if (state.songPlaying) {
        stopCellPreview();
        stopSong();
      } else if (song.length > 0) {
        playSongFromPlayhead();
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [noSongAndNoSeqs, state.songPlaying, song.length, stopSong, playSongFromPlayhead]);

  return (
    <div className="song-page song-arrange-panel">
      <KitCard ariaLabel="Song Arrange">
        <div
          className="song-arr-head"
          onContextMenu={(e) => {
            e.preventDefault();
            openStepMenu(e.clientX, e.clientY);
          }}
        >
          <div className="song-arr-title-group">
            <h2>Song Arrange</h2>
            {activeKitName && (
              <span className="song-arr-meta">{activeKitName} · {Math.round(state.transport.bpm)} BPM</span>
            )}
          </div>
          <div className="song-header-controls">
            <KitButton
              variant="toggle"
              className={`song-loop-btn${state.songLoopEnabled ? ' on' : ' off'}`}
              active={state.songLoopEnabled}
              disabled={noSongAndNoSeqs}
              aria-pressed={state.songLoopEnabled}
              onClick={() => setSongLoop({ loopEnabled: !state.songLoopEnabled })}
            >
              Loop
            </KitButton>
            <KitButton
              variant="song-play"
              className={`song-play-btn${state.songPlaying ? ' playing' : ''}`}
              disabled={noSongAndNoSeqs || (song.length === 0 && !state.songPlaying)}
              aria-label="Play song"
              onClick={() => playSongFromPlayhead()}
            >
              ▶
            </KitButton>
            <KitButton
              variant="normal"
              className="song-stop-btn"
              disabled={noSongAndNoSeqs}
              aria-label="Stop song"
              onClick={() => {
                stopCellPreview();
                stopSong();
              }}
              onDoubleClick={() => {
                stopCellPreview();
                stopAll();
              }}
            >
              ■
            </KitButton>
            <label className="song-zoom-ctrl">
              <span>Zoom</span>
              <input
                type="range"
                min={1}
                max={64}
                step={1}
                value={barsAcross}
                disabled={noSongAndNoSeqs}
                aria-label="Zoom"
                onWheel={(e) => {
                  if (noSongAndNoSeqs) return;
                  e.preventDefault();
                  applyZoom(barsAcross + (e.deltaY > 0 ? 2 : -2));
                }}
                onChange={(e) => applyZoom(Number(e.target.value))}
              />
              <span className="song-zoom-readout">Zoom {barsAcross} bars</span>
            </label>
            <KitButton
              variant="toggle"
              className={`song-fold-btn${!foldAll128 ? ' on' : ' off'}`}
              active={!foldAll128}
              disabled={noSongAndNoSeqs || !hasMusicalRows}
              aria-pressed={!foldAll128}
              title={!foldAll128 ? 'Folded: empty rows hidden (click to show all 128)' : 'Unfolded: showing all 128 rows (click to fold empty)'}
              onClick={() => setFoldAll128(!foldAll128)}
            >
              Fold
            </KitButton>
            {musicalTracks.length > 1 && activeMusicalTrack && (
              <select
                aria-label="Project track"
                value={activeMusicalTrack.trackIndex}
                onChange={(e) => selectProjectTrack(Number(e.target.value))}
              >
                {musicalTracks.map((mt) => (
                  <option key={mt.trackIndex} value={mt.trackIndex}>{mt.name}</option>
                ))}
              </select>
            )}
          </div>
        </div>

        {noSongAndNoSeqs ? (
          <div className="song-empty-record-msg">Record sequences to start arranging</div>
        ) : (
        <div
          ref={scrollWrapRef}
          className="song-arr-wrap"
          style={{ '--song-ctl-w': `${ctlWidth}px` } as React.CSSProperties}
        >
          <div className="song-arr-inner" style={{ width: `${ctlWidth + timelineWidthPx}px` }}>
            {/* Loop brace row: green when Loop on, grey when Loop off, no overlapped text */}
            <div className="song-arr-row song-brace-row">
              <div className="song-arr-ctl-sticky" />
              <div ref={braceTrackRef} className="song-brace-track" style={{ width: `${timelineWidthPx}px` }}>
                {totalBars > 0 && (
                  <KitLoopBrace
                    leftPx={braceLeftPx}
                    widthPx={braceWidthPx}
                    label=""
                    className={state.songLoopEnabled ? 'on' : 'off'}
                    onBodyPointerDown={startBraceDrag('move')}
                    onStartHandlePointerDown={startBraceDrag('start')}
                    onEndHandlePointerDown={startBraceDrag('end')}
                  />
                )}
              </div>
            </div>

            {/* Timeline chips row: sequence name only, dynamic width, click selects only, drag reorders */}
            <div
              className="song-arr-row song-chips-row"
              onContextMenu={(e) => {
                e.preventDefault();
                openStepMenu(e.clientX, e.clientY);
              }}
            >
              <div className="song-arr-ctl-sticky" />
              <div className="song-chips-track" style={{ width: `${timelineWidthPx}px` }}>
                {song.length === 0 ? (
                  <div className="song-steps-empty-inline" />
                ) : (
                  stepSpans.map(({ step, seq, isMissing, stepBars, startBar }, idx) => {
                    const leftPx = Math.round(startBar * pxPerBar);
                    const chipBg = step.color || DEFAULT_TRACK_COLOR;
                    const chipFg = contrastTextColor(chipBg);
                    const isSel = selected?.id === step.id;
                    const isPlaying = state.songPlaying && state.songCurrent === step.id;
                    const isDragging = Boolean(dragState?.active && dragState.stepId === step.id);
                    const isDropTarget = Boolean(dragState?.active && dragState.overIdx === idx && dragState.stepId !== step.id);
                    const chipLabel = seq && !isMissing
                      ? `${seq.name} (${seqBracketLabel(seq.id)})`
                      : `Missing ${step.sequence}`;
                    const chipBarsText = isMissing ? '0 bars' : `${stepBars} bars`;
                    const spanPx = Math.round(stepBars * pxPerBar);
                    const widthPx = isMissing
                      ? Math.min(MISSING_CHIP_MIN_PX, Math.max(24, spanPx || 24))
                      : Math.max(2, spanPx - (spanPx > 6 ? 2 : 0));
                    const isNarrow = widthPx < 48;
                    const isTiny = widthPx < 36;
                    return (
                      <div
                        key={step.id}
                        data-step-index={idx}
                        role="button"
                        tabIndex={0}
                        aria-label={chipLabel}
                        className={`song-chip${isSel ? ' sel' : ''}${isPlaying ? ' playing' : ''}${isMissing ? ' missing' : ''}${isDragging ? ' dragging' : ''}${isDropTarget ? ' drop-target' : ''}${isNarrow ? ' narrow' : ''}${isTiny ? ' tiny' : ''}`}
                        style={{
                          position: 'absolute',
                          left: `${leftPx}px`,
                          width: `${widthPx}px`,
                          background: isMissing ? undefined : chipBg,
                          color: isMissing ? undefined : chipFg,
                        }}
                        onPointerDown={(e) => {
                          if (e.button === 2) return;
                          clearLongPress();
                          if (e.pointerType === 'touch') {
                            const cx = e.clientX, cy = e.clientY;
                            longPressTimer.current = window.setTimeout(() => {
                              setDragState(null);
                              openStepMenu(cx, cy, step.id);
                            }, 500);
                          }
                          const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
                          setDragState({
                            stepId: step.id,
                            label: chipLabel,
                            barsText: chipBarsText,
                            bg: chipBg,
                            fg: chipFg,
                            width: Math.max(widthPx, rect.width),
                            height: Math.max(40, rect.height),
                            startX: e.clientX,
                            startY: e.clientY,
                            curX: e.clientX,
                            curY: e.clientY,
                            active: false,
                            overIdx: null,
                          });
                        }}
                        onContextMenu={(e) => {
                          e.preventDefault();
                          e.stopPropagation();
                          openStepMenu(e.clientX, e.clientY, step.id);
                        }}
                      >
                        <span className="song-chip-name">{chipLabel}</span>
                        <span className="song-chip-bars">{chipBarsText}</span>
                      </div>
                    );
                  })
                )}
              </div>
            </div>

            {/* Dynamic bar number row below timeline chips: click snaps playhead to nearest beat */}
            <div className="song-arr-row song-bar-row">
              <div className="song-arr-ctl-sticky" />
              <div
                className="song-bar-track"
                style={{ width: `${timelineWidthPx}px` }}
                onClick={(e) => {
                  if (totalBars <= 0) return;
                  const rect = e.currentTarget.getBoundingClientRect();
                  const localX = Math.max(0, e.clientX - rect.left);
                  const snapDiv = show16thLabels ? 16 : 4;
                  const snapped = Math.max(0, Math.min(totalBars, Math.round((localX / pxPerBar) * snapDiv) / snapDiv));
                  seekSongPlayhead(snapped);
                }}
              >
                {totalBars > 0 && (
                  <Timeline.Root start={0} end={totalBars * 4} className="song-daw-ruler-root" style={{ width: `${timelineWidthPx}px`, height: '22px' }}>
                    <Timeline.Ruler grid={timelineGrid} spacing={rulerSpacing} className="song-daw-ruler" />
                  </Timeline.Root>
                )}
              </div>
            </div>

            <div className="song-arr-lanes-box">
              {totalBars > 0 && (
                <div style={{ position: 'absolute', top: 0, bottom: 0, left: `${ctlWidth}px`, width: `${timelineWidthPx}px`, pointerEvents: 'none', zIndex: 0 }}>
                  <Timeline.Root start={0} end={totalBars * 4} position={displayBar * 4} style={{ width: `${timelineWidthPx}px`, height: '100%' }}>
                    <Timeline.Grid grid={timelineGrid} spacing={6} className="song-daw-grid-beat" />
                    <Timeline.Grid grid={timelineGrid} spacing={Math.max(12, pxPerBar)} className="song-daw-grid-bar" />
                    <Timeline.Playhead className="song-daw-playhead" />
                  </Timeline.Root>
                </div>
              )}

              {hasMusicalRows && activeMusicalTrack ? (() => {
                let lastBank = '';
                return partRows.map((pr) => {
                  const showBankHeader = pr.bank !== lastBank;
                  lastBank = pr.bank;
                  const rowSelected = state.selectedPartKey === pr.partKey;
                  const dimByOtherSolo = anyPartSolo && !pr.soloed;
                  const fallbackTrack = tracks[0] ?? state.tracks[0];
                  return (
                    <div key={pr.partKey}>
                      {showBankHeader && (
                        <div className="song-bank-header" aria-label={pr.bank}>
                          <span className="song-bank-badge">{pr.bank}</span>
                          <strong>PAD BANK {pr.bank}</strong>
                        </div>
                      )}
                      <KitArrangeLane
                        dimmed={pr.muted || dimByOtherSolo}
                        selected={rowSelected}
                        controls={
                          <>
                            <span className="song-row-bar" style={{ background: pr.color }} aria-hidden="true" />
                            <button
                              type="button"
                              className="song-track-name song-track-select"
                              title={pr.label}
                              aria-pressed={rowSelected}
                              onClick={() => selectSongPart(pr.partKey)}
                            >
                              <span className="song-track-sample">{pr.sampleName || pr.bp}</span>
                              <span className="song-track-bp">{pr.bp}</span>
                            </button>
                            <div className="song-ms-stack">
                              <button
                                type="button"
                                className={`song-ms-btn${pr.muted ? ' m-on' : ''}`}
                                aria-pressed={pr.muted}
                                onClick={() => setPartMute(pr.partKey, !pr.muted)}
                              >
                                M
                              </button>
                              <button
                                type="button"
                                className={`song-ms-btn${pr.soloed ? ' s-on' : ''}`}
                                aria-pressed={pr.soloed}
                                onClick={() => setPartSolo(pr.partKey, !pr.soloed)}
                              >
                                S
                              </button>
                            </div>
                            <div
                              className="song-ctl-resize"
                              role="separator"
                              aria-orientation="vertical"
                              aria-label="Resize track header width"
                              onPointerDown={startCtlResize}
                            />
                          </>
                        }
                        blocks={
                          <ArrangeLaneCells
                            track={fallbackTrack}
                            partKey={pr.partKey}
                            projectTrackIdx={activeMusicalTrack.trackIndex}
                            midiNote={pr.midiNote}
                            rowColor={pr.color}
                            rowMuted={pr.soloed ? false : pr.muted}
                            dimByOtherSolo={dimByOtherSolo}
                            stepSpans={stepSpans}
                            totalBars={totalBars}
                            pxPerBar={pxPerBar}
                            selectedStepId={selected?.id}
                            playingStepId={state.songPlaying ? state.songCurrent : undefined}
                            onSelectCell={(hit) => {
                              selectSongPart(pr.partKey);
                              selectSongStep(hit.stepId);
                            }}
                            onDoubleClickCell={(hit) => {
                              const sampleFile = activeMusicalTrack.sampleFileForNote[pr.midiNote];
                              const sp = stepSpans.find((x) => x.step.id === hit.stepId);
                              if (!sampleFile || !sp) return;
                              const stepBpm = sp.step.tempoBpm > 0 ? sp.step.tempoBpm : state.transport.bpm;
                              const cellDurSec = Math.max(0.1, (sp.seqBars * 240) / Math.max(20, stepBpm));
                              stopCellPreview();
                              void auditionSample(unitUrl, sampleFile, 0, cellDurSec);
                              previewTimerRef.current = window.setTimeout(() => {
                                previewTimerRef.current = null;
                              }, Math.round(cellDurSec * 1000));
                            }}
                            onCellContextMenu={(x, y, hit) => {
                              const curStep = song.find((s) => s.id === hit.stepId);
                              openCellMenu(x, y, hit.stepId, pr.pad, hit.isCellMuted, pr.partKey, curStep?.cellPartColors?.[pr.partKey] || pr.color);
                            }}
                            onCellLongPressStart={(x, y, hit) => {
                              clearLongPress();
                              longPressTimer.current = window.setTimeout(() => {
                                const curStep = song.find((s) => s.id === hit.stepId);
                                openCellMenu(x, y, hit.stepId, pr.pad, hit.isCellMuted, pr.partKey, curStep?.cellPartColors?.[pr.partKey] || pr.color);
                              }, 500);
                            }}
                            onCellLongPressEnd={clearLongPress}
                          />
                        }
                      />
                    </div>
                  );
                });
              })() : tracks.map((t) => {
                return (
                  <KitArrangeLane
                    key={t.id}
                    dimmed={t.mute}
                    selected={t.id === selectedTrack}
                    controls={
                      <>
                        <button
                          type="button"
                          className="song-track-name song-track-select"
                          title={`${t.id}. ${t.name}`}
                          aria-pressed={t.id === selectedTrack}
                          aria-label={`Select track ${t.id} ${t.name}`}
                          onClick={() => selectTrack(t.id)}
                        >
                          <span className="n">{t.id}</span>{t.name}
                        </button>
                        <div className="song-ms-stack">
                          <button
                            type="button"
                            className={`song-ms-btn${t.mute ? ' m-on' : ''}`}
                            aria-pressed={t.mute}
                            aria-label={`Mute track ${t.id}`}
                            onClick={() => setMutes({ [t.id]: !t.mute })}
                          >
                            M
                          </button>
                          <button
                            type="button"
                            className={`song-ms-btn${t.solo ? ' s-on' : ''}`}
                            aria-pressed={t.solo}
                            aria-label={`Solo track ${t.id}`}
                            onClick={() => setSolo(t.id, !t.solo)}
                          >
                            S
                          </button>
                        </div>
                        <div
                          className="song-ctl-resize"
                          role="separator"
                          aria-orientation="vertical"
                          aria-label="Resize track header width"
                          onPointerDown={startCtlResize}
                        />
                      </>
                    }
                    blocks={
                      <ArrangeLaneCells
                        track={t}
                        stepSpans={stepSpans}
                        totalBars={totalBars}
                        pxPerBar={pxPerBar}
                        selectedStepId={selected?.id}
                        playingStepId={state.songPlaying ? state.songCurrent : undefined}
                        onSelectCell={(hit) => {
                          selectTrack(t.id);
                          selectSongStep(hit.stepId);
                        }}
                        onCellContextMenu={(x, y, hit) => openCellMenu(x, y, hit.stepId, t.id, hit.isCellMuted)}
                        onCellLongPressStart={(x, y, hit) => {
                          clearLongPress();
                          longPressTimer.current = window.setTimeout(() => {
                            openCellMenu(x, y, hit.stepId, t.id, hit.isCellMuted);
                          }, 500);
                        }}
                        onCellLongPressEnd={clearLongPress}
                      />
                    }
                  />
                );
              })}
            </div>
          </div>
        </div>
        )}
      </KitCard>

      {dragState?.active && (
        <div
          className="song-chip song-chip-drag-ghost"
          aria-hidden="true"
          style={{
            position: 'fixed',
            left: `${dragState.curX - dragState.width / 2}px`,
            top: `${dragState.curY - dragState.height / 2}px`,
            width: `${dragState.width}px`,
            height: `${dragState.height}px`,
            background: dragState.bg,
            color: dragState.fg,
            pointerEvents: 'none',
            zIndex: 999,
          }}
        >
          <span className="song-chip-name">{dragState.label}</span>
          <span className="song-chip-bars">{dragState.barsText}</span>
        </div>
      )}

      {menu && (
        <KitContextMenu
          x={menu.x}
          y={menu.y}
          items={menu.items}
          footer={inlineMenuColor ? (
            <PalettePicker
              label={inlineMenuColor.kind === 'cell' ? 'Cell colour' : 'Step color'}
              value={inlineMenuColor.color}
              defaultOpen={true}
              onSelect={(hex) => {
                if (inlineMenuColor.kind === 'cell') {
                  setCellPartColor(inlineMenuColor.stepId, inlineMenuColor.partKey, hex);
                } else {
                  updateSongStep(inlineMenuColor.stepId, { color: hex });
                }
                setInlineMenuColor(null);
                setMenu(null);
              }}
            />
          ) : undefined}
          onClose={() => {
            setInlineMenuColor(null);
            setMenu(null);
          }}
        />
      )}

      <KitDialog
        open={clearConfirmOpen}
        title="Clear the whole song chain?"
        onClose={() => setClearConfirmOpen(false)}
      >
        <div className="row" style={{ justifyContent: 'flex-end', gap: 8, marginTop: 12 }}>
          <KitButton variant="normal" onClick={() => setClearConfirmOpen(false)}>
            Cancel
          </KitButton>
          <KitButton
            variant="danger"
            onClick={() => {
              setClearConfirmOpen(false);
              clearSong();
            }}
          >
            Clear All
          </KitButton>
        </div>
      </KitDialog>
    </div>
  );
}

export function PadFxPanel() {
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const setPage = useStore((s) => s.setPage);
  const remoteTap = useStore((s) => s.remoteTap);
  const pf = recObj(state.wingman0336.padFx);
  const stack = Array.isArray(pf.stack) ? pf.stack.map(String) : [];
  const bypass = Array.isArray(pf.bypass) ? pf.bypass.map(Boolean) : [];
  const fixedValue = typeof pf.fixedValue === 'number' ? Math.max(0, Math.min(100, pf.fixedValue)) : 100;
  const KNOB_FX_PRESETS = ['Filter', 'Lowpass', 'Highpass', 'Bitcrush', 'Delay', 'Reverb', 'Tape Stop', 'Distortion'];
  const [fxType, setFxType] = useState(typeof pf.knobFxSelected === 'string' && pf.knobFxSelected !== 'None' ? pf.knobFxSelected : 'Filter');
  const [amount, setAmount] = useState(typeof pf.amount === 'number' ? pf.amount : 0.5);
  const [newSlotFx, setNewSlotFx] = useState('Beat Repeat');

  useEffect(() => {
    if (typeof pf.knobFxSelected === 'string' && pf.knobFxSelected !== 'None') {
      setFxType(pf.knobFxSelected);
    }
    if (typeof pf.amount === 'number') setAmount(pf.amount);
  }, [pf.knobFxSelected, pf.amount]);

  const sendPf = (id: string, color: 'sampqol' | 'dfos' | 'both', patch: Record<string, unknown>) => {
    logControlClick(id, color);
    void command({ type: 'set_pad_fx', ...patch }, (s) => {
      s.wingman0336 = { ...s.wingman0336, padFx: { ...recObj(s.wingman0336.padFx), ...patch } };
      return s;
    });
  };

  const moveSlot = (i: number, dir: -1 | 1) => {
    const j = i + dir;
    if (j < 0 || j >= stack.length) return;
    const nextStack = [...stack];
    const nextBypass = stack.map((_, idx) => Boolean(bypass[idx]));
    [nextStack[i], nextStack[j]] = [nextStack[j], nextStack[i]];
    [nextBypass[i], nextBypass[j]] = [nextBypass[j], nextBypass[i]];
    sendPf(`padfx-slot-move-${i}`, 'sampqol', { stack: nextStack, bypass: nextBypass });
  };

  return (
    <section className="panel" aria-label="Pad FX">
      <div className="panel-head">
        <h2>Pad FX</h2>
        <span className="muted">stack up to 4 · latch · Fixed fader · Flex Beat · Color Comp · Knob FX · F43 rejected</span>
      </div>
      <div className="row wrap mixer-status-badges">
        <span className="mixer-badge sidecar">Sidecar / model only — unit DSP hook unpinned</span>
        <span className="mixer-badge muted-badge">Real surface triggers: Unit PAD FX / Unit KNOB FX</span>
      </div>
      <div className="row wrap">
        <button type="button" className="src-both" onClick={() => { logControlClick('padfx-btn', 'both'); remoteTap('pad_fx'); }}>Unit PAD FX</button>
        <button type="button" className="src-both" onClick={() => { logControlClick('knobfx-btn', 'both'); remoteTap('knob_fx'); }}>Unit KNOB FX</button>
        <button type="button" className="src-both" onClick={() => { logControlClick('padfx-open-mixer', 'both'); setPage('mixer'); }}>Opens Mixer</button>
      </div>
      <div className="row wrap">
        <label className="inline">Pad FX add to stack ({stack.length}/4)
          <select value={newSlotFx} onChange={(e) => setNewSlotFx(e.target.value)}>
            {['Beat Repeat', 'Lowpass Filter', 'Tape Stop', 'Scatter', 'Bitcrush', 'Delay Sync', 'Reverb Hall', 'Color Comp'].map((f) => (
              <option key={f} value={f}>{f}</option>
            ))}
          </select></label>
        <button type="button" className="src-sampqol" disabled={stack.length >= 4}
          onClick={() => sendPf('padfx-stack-add', 'sampqol', { stack: [...stack, newSlotFx], bypass: [...stack.map((_, idx) => Boolean(bypass[idx])), false] })}>Stack +</button>
        <button type="button" className={`src-sampqol toggle${pf.latch ? ' on' : ''}`} aria-pressed={Boolean(pf.latch)}
          onClick={() => sendPf('padfx-latch', 'sampqol', { latch: !pf.latch })}>Latch {pf.latch ? 'on' : 'off'}</button>
        <button type="button" className={`src-sampqol toggle${pf.fixedFader ? ' on' : ''}`} aria-pressed={Boolean(pf.fixedFader)}
          onClick={() => sendPf('padfx-fixed-fader', 'sampqol', { fixedFader: !pf.fixedFader })}>Fixed fader {pf.fixedFader ? 'on' : 'off'}</button>
        <label className="inline">Fixed %
          <input type="range" min={0} max={100} step={1} value={fixedValue}
            disabled={!pf.fixedFader}
            aria-label="Pad FX Fixed value percent"
            onChange={(e) => sendPf('padfx-fixed-val', 'sampqol', { fixedValue: Number(e.target.value) })} />
          <span>{Math.round(fixedValue)}%</span>
        </label>
        <button type="button" className={`src-dfos toggle${pf.flexBeat ? ' on' : ''}`} aria-pressed={Boolean(pf.flexBeat)}
          onClick={() => sendPf('padfx-flex-beat', 'dfos', { flexBeat: !pf.flexBeat })}>Flex Beat {pf.flexBeat ? 'on' : 'off'}</button>
      </div>
      {stack.length > 0 && (
        <ul className="file-list">
          {stack.map((fx, i) => {
            const isBypassed = Boolean(bypass[i]);
            return (
              <li key={`${fx}-${i}`} className="row wrap">
                <span style={{ opacity: isBypassed ? 0.5 : 1 }}>Slot {i + 1}: <strong>{fx}</strong>{isBypassed ? ' (bypassed)' : ''}</span>
                <button type="button" className={`src-sampqol toggle${isBypassed ? ' on' : ''}`}
                  onClick={() => {
                    const nextB = stack.map((_, idx) => idx === i ? !isBypassed : Boolean(bypass[idx]));
                    sendPf(`padfx-slot-bypass-${i}`, 'sampqol', { bypass: nextB });
                  }}>{isBypassed ? 'Bypassed' : 'Active'}</button>
                <button type="button" className="src-dfos" disabled={i === 0} onClick={() => moveSlot(i, -1)}>↑</button>
                <button type="button" className="src-dfos" disabled={i === stack.length - 1} onClick={() => moveSlot(i, 1)}>↓</button>
                <button type="button" className="src-sampqol" onClick={() => {
                  const next = stack.filter((_, j) => j !== i);
                  const nextB = stack.map((_, idx) => Boolean(bypass[idx])).filter((_, j) => j !== i);
                  sendPf(`padfx-slot-rm-${i}`, 'sampqol', { stack: next, bypass: nextB });
                }}>Remove slot</button>
              </li>
            );
          })}
        </ul>
      )}
      <div className="row wrap">
        <label className="inline">Knob FX Preset
          <select aria-label="Knob FX Preset"
            value={KNOB_FX_PRESETS.includes(fxType) ? fxType : ''}
            onChange={(e) => { if (e.target.value) setFxType(e.target.value); }}>
            <option value="">(custom)</option>
            {KNOB_FX_PRESETS.map((p) => <option key={p} value={p}>{p}</option>)}
          </select></label>
        <input aria-label="Knob FX custom name" value={fxType}
          onChange={(e) => setFxType(e.target.value)} placeholder="Custom FX name" style={{ width: '9rem' }} />
        <label className="inline">Amount
          <input type="number" min={0} max={1} step={0.01} value={amount}
            onChange={(e) => setAmount(Math.max(0, Math.min(1, Number(e.target.value) || 0)))} style={{ width: '4.5rem' }} /></label>
        <button type="button" className="src-sampqol" disabled={!fxType.trim()}
          onClick={() => {
            logControlClick('padfx-set-knob', 'sampqol');
            void command({ type: 'set_knob_fx', fx: fxType.trim(), amount }, (s) => s);
            sendPf('padfx-save-knob', 'sampqol', { knobFxSelected: fxType.trim(), amount });
          }}>Set Knob FX</button>
        <button type="button" className={`src-sampqol toggle${pf.knobFxHold ? ' on' : ''}`}
          onClick={() => sendPf('knobfx-hold', 'sampqol', { knobFxHold: !pf.knobFxHold })}>Hold {pf.knobFxHold ? 'on' : 'off'}</button>
        <button type="button" className={`src-sampqol toggle${pf.knobFxBypass ? ' on' : ''}`}
          onClick={() => sendPf('knobfx-bypass', 'sampqol', { knobFxBypass: !pf.knobFxBypass })}>Bypass {pf.knobFxBypass ? 'on' : 'off'}</button>
      </div>
      <div className="row wrap">
        {([['hidePadFx', 'Hide Pad FX'], ['hideFlexBeat', 'Hide Flex Beat'], ['hideColorComp', 'Hide Color Comp'], ['hideKnobFx', 'Hide Knob FX'], ['hideMasterSlot', 'Hide Master Slot']] as const).map(([k, lbl]) => (
          <button key={k} type="button" className={`src-dfos toggle${pf[k] ? ' on' : ''}`}
            onClick={() => sendPf(`padfx-${k}`, 'dfos', { [k]: !pf[k] })}>{lbl}</button>
        ))}
      </div>
      <div className="row wrap">
        <button type="button" className="src-sampqol" onClick={() => {
          if (!window.confirm('Print Pad FX into pad audio (destructive)?')) return;
          logControlClick('padfx-print', 'sampqol');
          void command({ type: 'print_pad_fx', pad: state.selection.pad, confirm: true }, (s) => s);
        }}>Print Pad FX</button>
        <button type="button" className="src-sampqol" onClick={() => {
          if (!window.confirm('Print Knob FX into pad audio (destructive)?')) return;
          logControlClick('knobfx-print', 'sampqol');
          void command({ type: 'print_knob_fx', pad: state.selection.pad, confirm: true }, (s) => s);
        }}>Print Knob FX</button>
        <button type="button" className="src-dfos danger" onClick={() => {
          if (!window.confirm('Remove entire Pad FX stack?')) return;
          logControlClick('padfx-remove-all', 'dfos');
          void command({ type: 'remove_pad_fx', confirm: true }, (s) => s);
        }}>Remove Pad FX</button>
      </div>
      <p className="muted">Status: PAD FX / KNOB FX panel buttons use real surface triggers; stack, bypass, reorder, latch, Fixed fader + %, Flex Beat, Color Comp, hide states, Knob FX, and print requests save in shared model &amp; <code>.wmqol</code> sidecar (unit engine hook <code>padfx.engine-control</code> unpinned). F43 macros/XY/snapshots/mastering rejected.</p>
    </section>
  );
}

export function SampleSelectPanel() {
  const state = useStore((s) => s.state);
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command);
  const remoteTap = useStore((s) => s.remoteTap);
  const note = useStore((s) => s.note);
  const ss = recObj(state.wingman0336.sampleSelect);
  const mk = recObj(ss.matchKey);
  const pool = Array.isArray(ss.pool) ? ss.pool.map(String) : [];

  const [path, setPath] = useState(typeof ss.lastFolder === 'string' && ss.rememberFolder ? ss.lastFolder : '');
  const [entries, setEntries] = useState<UnitFileEntry[]>([]);
  const [expItems, setExpItems] = useState<Record<string, unknown>[]>([]);
  const [expansions, setExpansions] = useState<Record<string, unknown>[]>([]);
  const [inspectResult, setInspectResult] = useState<Record<string, unknown> | null>(null);
  const [sampleInfo, setSampleInfo] = useState<Record<string, unknown> | null>(null);
  const [error, setError] = useState('');
  const [targetPad, setTargetPad] = useState(state.selection.pad || 1);
  const [targetNote, setTargetNote] = useState(typeof mk.targetNote === 'string' ? mk.targetNote : 'C');
  const [warpBpm, setWarpBpm] = useState(120);
  const [semitones, setSemitones] = useState(typeof mk.semitones === 'number' ? mk.semitones : 0);
  const [filter, setFilter] = useState('');
  const [sortBy, setSortBy] = useState<'name' | 'size'>('name');
  const [hideAutorun, setHideAutorun] = useState(ss.hideAutorun !== false);
  const [homeFolder, setHomeFolder] = useState(typeof ss.homeFolder === 'string' ? ss.homeFolder : 'Samples');
  const [tagDraft, setTagDraft] = useState('');

  const refresh = async (p: string) => {
    setPath(p); setError('');
    try { setEntries(await listFiles(unitUrl, p)); }
    catch (e) { setEntries([]); setError(e instanceof Error ? e.message : 'list failed'); }
  };
  useEffect(() => { void refresh(path); }, [unitUrl]);

  const shown = entries
    .filter((e) => (!hideAutorun || (!e.name.startsWith('.') && e.name !== 'autorun' && e.name !== 'autorun.sh')))
    .filter((e) => e.name.toLowerCase().includes(filter.toLowerCase()))
    .sort((a, b) => sortBy === 'name' ? a.name.localeCompare(b.name) : b.size - a.size);

  const probeOrDecode = async (rel: string) => {
    logControlClick('sample-select-probe', 'sampqol');
    setError('');
    try {
      const info = await probeSampleFile(unitUrl, 'card', rel);
      setSampleInfo(info);
      if (typeof info.detectedMidi === 'number' && info.detectedMidi >= 0) {
        const tgtMidi = 60 + Math.max(0, NOTE_NAMES.indexOf(targetNote));
        setSemitones(tgtMidi - info.detectedMidi);
      }
      const lrel = rel.toLowerCase();
      if (lrel.endsWith('.flac') || lrel.endsWith('.mp3')) {
        try {
          const buf = await downloadFileBytes(unitUrl, rel);
          const decoded = await decodeAndEncodeWav(buf);
          setSampleInfo((prev) => ({
            ...(prev ?? {}),
            decodeStatus: 'preview-only (browser AudioContext ready)',
            browserPeaks: decoded.peaks,
            browserDurationSec: decoded.durationSec,
          }));
          const baseName = (rel.split('/').pop() ?? 'sample').replace(/\.(flac|mp3)$/i, '.wav');
          const wavRel = `WingmanQOL/ProjectData/${baseName}`;
          await uploadRawBytes(unitUrl, wavRel, decoded.wavBytes);
          void command({ type: 'record_decoded_source', originalPath: rel, wavPath: wavRel, status: 'transcoded-loaded' }, (s) => s);
          setSampleInfo((prev) => ({ ...(prev ?? {}), decodeStatus: 'transcoded-loaded', transcodedWavPath: wavRel }));
          note(`Decoded ${rel} -> ${wavRel} (original recorded in sidecar).`);
        } catch (e) {
          note(`FLAC/MP3 browser decode note: ${e instanceof Error ? e.message : 'failed'}`);
        }
      }
    } catch (e) {
      setError(e instanceof Error ? e.message : 'probe failed');
    }
  };

  return (
    <section className="panel" aria-label="Sample Select">
      <div className="panel-head"><h2>Sample Select — mirror SAMPLE SELECT (no SHIFT)</h2>
        <span className="muted">{path || 'root'} · {shown.length} shown · autorun hidden: {String(hideAutorun)}</span></div>
      <div className="row wrap">
        <button type="button" className="src-both" onClick={() => { logControlClick('sample-select-hw', 'both'); remoteTap('sample_select'); }}>Hardware SAMPLE SELECT</button>
        <button type="button" className="src-sampqol" disabled={!path} onClick={() => {
          const parts = path.split('/').filter(Boolean); parts.pop(); void refresh(parts.join('/'));
        }}>Up</button>
        <button type="button" className="src-sampqol" onClick={() => void refresh(homeFolder)}>Go Home ({homeFolder})</button>
        <input value={filter} onChange={(e) => setFilter(e.target.value)} placeholder="search / filter" aria-label="Filter samples" />
        <label className="inline">Sort
          <select value={sortBy} onChange={(e) => setSortBy(e.target.value as 'name' | 'size')}>
            <option value="name">Name</option><option value="size">Size</option>
          </select></label>
        <label className="inline">Target pad
          <select value={targetPad} onChange={(e) => setTargetPad(Number(e.target.value))}>
            {Array.from({ length: 16 }, (_, i) => <option key={i + 1} value={i + 1}>{i + 1}</option>)}
          </select></label>
      </div>
      <div className="row wrap">
        <label className="inline">Home folder
          <input value={homeFolder} onChange={(e) => setHomeFolder(e.target.value)} style={{ width: '9rem' }} /></label>
        <button type="button" className="src-sampqol" onClick={() => {
          logControlClick('sample-select-save-prefs', 'sampqol');
          void command({ type: 'set_sample_select', homeFolder, lastFolder: path, hideAutorun }, (s) => s);
        }}>Save folder prefs</button>
        <button type="button" className={`src-sampqol toggle${hideAutorun ? ' on' : ''}`}
          onClick={() => setHideAutorun(!hideAutorun)}>Hide autorun {hideAutorun ? 'on' : 'off'}</button>
        <button type="button" className="src-dfos" onClick={() => {
          logControlClick('scan-expansions', 'dfos');
          void scanExpansions(unitUrl, path, typeof ss.kitHome === 'string' ? ss.kitHome : 'Kits')
            .then((r) => {
              setExpansions(Array.isArray(r.expansions) ? (r.expansions as Record<string, unknown>[]) : []);
              setExpItems(Array.isArray(r.items) ? (r.items as Record<string, unknown>[]) : []);
              note(`Scanned expansions/kits: ${(r.items as unknown[] | undefined)?.length ?? 0} entries.`);
            })
            .catch((e) => setError(e instanceof Error ? e.message : 'scan failed'));
        }}>Scan Expansions / Kits</button>
      </div>
      <div className="row wrap" aria-label="Match Key and Pitch">
        <strong>Match Key:</strong>
        <span className="badge">Detected: {String(sampleInfo?.detectedKey ?? mk.detectedKey ?? 'unknown')}</span>
        <label className="inline">Target note
          <select value={targetNote} onChange={(e) => {
            const next = e.target.value; setTargetNote(next);
            const detMidi = typeof sampleInfo?.detectedMidi === 'number' ? sampleInfo.detectedMidi : Number(mk.detectedMidi ?? -1);
            if (detMidi >= 0) setSemitones((60 + NOTE_NAMES.indexOf(next)) - detMidi);
          }}>
            {NOTE_NAMES.map((n) => <option key={n} value={n}>{n}</option>)}
          </select></label>
        <label className="inline">Semitones Δ
          <input type="number" min={-24} max={24} value={semitones}
            onChange={(e) => setSemitones(Math.max(-24, Math.min(24, Number(e.target.value) || 0)))} /></label>
        <label className="inline">Warp BPM
          <input type="number" min={30} max={300} value={warpBpm}
            onChange={(e) => setWarpBpm(Number(e.target.value) || 120)} /></label>
        <button type="button" className="src-sampqol" onClick={() => {
          logControlClick('match-key-apply', 'sampqol');
          void command({
            type: 'match_key_apply', pad: targetPad, targetNote,
            targetMidi: 60 + Math.max(0, NOTE_NAMES.indexOf(targetNote)),
            detectedMidi: typeof sampleInfo?.detectedMidi === 'number' ? sampleInfo.detectedMidi : 60,
            detectedKey: String(sampleInfo?.detectedKey ?? mk.detectedKey ?? 'C'),
            semitones, autoWarp: true,
          }, (s) => s);
        }}>Apply Match Key ({semitones >= 0 ? `+${semitones}` : semitones} st) to Pad {targetPad}</button>
        <button type="button" className="src-dfos danger" onClick={() => {
          if (!window.confirm(`Confirm Load Bank (${state.padBank.letter})? Overwrites pads 1–16.`)) return;
          logControlClick('load-pad-bank', 'dfos');
          void command({ type: 'load_pad_bank', bank: state.padBank.letter, confirm: true }, (s) => s);
        }}>Load Bank (confirm)</button>
      </div>
      {sampleInfo && (
        <div className="callout">
          <strong>Sample Probe:</strong> <code>{String(sampleInfo.path ?? '')}</code> · decode status:{' '}
          <code>{String(sampleInfo.decodeStatus ?? 'unknown')}</code>
          {typeof sampleInfo.detail === 'string' && <p className="muted">{sampleInfo.detail}</p>}
          {Array.isArray(sampleInfo.peaks) && (
            <div className="trim-bar" aria-label="Waveform peaks preview" style={{ display: 'flex', alignItems: 'center', gap: 1 }}>
              {(sampleInfo.peaks as number[]).map((pk, idx) => (
                <div key={idx} style={{ flex: 1, height: `${Math.max(4, Math.round(pk * 100))}%`, background: '#4da3dd' }} />
              ))}
            </div>
          )}
        </div>
      )}
      {error && <p className="muted">{error}</p>}
      <ul className="file-list">
        {shown.filter((e) => e.directory).map((e) => (
          <li key={e.name}><button type="button" className="src-sampqol"
            onClick={() => void refresh(path ? `${path}/${e.name}` : e.name)}>{e.name}/</button></li>
        ))}
        {shown.filter((e) => !e.directory).map((e) => {
          const full = path ? `${path}/${e.name}` : e.name;
          const lower = e.name.toLowerCase();
          const isKitOrPkg = lower.endsWith('.xpm') || lower.endsWith('.sxq') || lower.endsWith('.xpn');
          return (
            <li key={e.name} className="row wrap">
              <span>{e.name}</span>
              <button type="button" className="src-sampqol" onClick={() => void probeOrDecode(full)}>Probe / Key / Decode</button>
              <button type="button" className="src-sampqol" onClick={() => {
                logControlClick('assign-pad', 'sampqol');
                void command({ type: 'assign_sample_to_pad', pad: targetPad, path: full, confirm: true }, (s) => s);
              }}>Load to pad {targetPad}</button>
              <button type="button" className="src-dfos" onClick={() => {
                logControlClick('add-pool', 'dfos');
                const nextPool = pool.includes(full) ? pool : [...pool, full];
                void command({ type: 'set_sample_select', pool: nextPool, ...(tagDraft ? { lastTag: tagDraft } : {}) }, (s) => s);
              }}>+ Pool</button>
              {isKitOrPkg && (
                <button type="button" className="src-dfos" onClick={() => {
                  logControlClick('inspect-kit-pkg', 'dfos');
                  void inspectKitOrSxq(unitUrl, 'card', full).then(setInspectResult).catch((err) => setError(err instanceof Error ? err.message : 'inspect failed'));
                }}>Inspect Kit / Keygroup / .sxq / .xpn</button>
              )}
            </li>
          );
        })}
      </ul>
      {inspectResult && (
        <div className="callout">
          <strong>Inspected:</strong> <code>{String(inspectResult.path ?? '')}</code> ({String(inspectResult.kind ?? 'archive')})
          {typeof inspectResult.missingCount === 'number' && (
            <p className="muted">Missing files: {inspectResult.missingCount} · Layers preserved (velocity/cycle/random/stack).</p>
          )}
          {inspectResult.kind === 'kit' || inspectResult.kind === 'keygroup' ? (
            <button type="button" className="src-dfos danger" onClick={() => {
              const kind = inspectResult.kind === 'keygroup' ? 'load_keygroup' : 'load_kit';
              if (!window.confirm(`Confirm ${kind} to track ${state.selection.track}, missing files=${String(inspectResult.missingCount ?? 0)}? Missing pads will be cleared empty.`)) return;
              logControlClick(kind, 'dfos');
              void command({ type: kind, ...inspectResult, confirm: true }, (s) => s);
            }}>Confirm Load {String(inspectResult.kind)}</button>
          ) : typeof inspectResult.name === 'string' && String(inspectResult.path ?? '').endsWith('.sxq') ? (
            <button type="button" className="src-dfos danger" onClick={() => {
              if (!window.confirm(`Confirm load .sxq "${String(inspectResult.name)}" (${String(inspectResult.bpm)} BPM, ${String(inspectResult.bars)} bars)? Snapshot first; no auto-overwrite.`)) return;
              logControlClick('load-sxq', 'dfos');
              void command({ type: 'load_sxq', ...inspectResult, confirm: true }, (s) => s);
            }}>Confirm Load .sxq</button>
          ) : Array.isArray(inspectResult.entries) ? (
            <button type="button" className="src-dfos danger" onClick={() => {
              if (!window.confirm(`Unpack .xpn to WingmanQOL/imported-xpn without overwriting?`)) return;
              logControlClick('unpack-xpn', 'dfos');
              void unpackXpn(unitUrl, String(inspectResult.path), 'WingmanQOL/imported-xpn', false)
                .then((r) => note(`Unpacked .xpn: ${String(r.unpacked)} files (${String(r.skipped)} skipped).`))
                .catch((err) => setError(err instanceof Error ? err.message : 'unpack failed'));
            }}>Unpack .xpn (safe)</button>
          ) : null}
        </div>
      )}
      {expansions.length > 0 && (
        <div className="callout"><strong>Expansion.xml packs ({expansions.length}):</strong>{' '}
          {expansions.map((x) => `${String(x.title || x.folder)} (${String(x.manufacturer || '—')})`).join(', ')}
        </div>
      )}
      {expItems.length > 0 && (
        <p className="muted">Found {expItems.length} kit/expansion/sample items across EXPANSIONS, Kit Home, current & allowed internal Kits.</p>
      )}
      <div className="row wrap">
        <label className="inline">Pool ({pool.length}) tag
          <input value={tagDraft} onChange={(e) => setTagDraft(e.target.value)} placeholder="tag e.g. drums" style={{ width: '9rem' }} /></label>
      </div>
    </section>
  );
}

export function SampleRecordPanel() {
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const remoteTap = useStore((s) => s.remoteTap);
  const sr = recObj(state.wingman0336.sampleRecord);

  const sendSr = (id: string, patch: Record<string, unknown>) => {
    logControlClick(id, 'sampqol');
    void command({ type: 'set_sample_record', ...patch }, (s) => {
      s.wingman0336 = { ...s.wingman0336, sampleRecord: { ...recObj(s.wingman0336.sampleRecord), ...patch } };
      return s;
    });
  };

  return (
    <section className="panel" aria-label="Sample Record">
      <div className="panel-head"><h2>Sample Record</h2>
        <span className="muted">SAMPLE RECORD arms · PLAY starts (no B3 start) · skip-back {String(sr.skipBackSec ?? 40)}s · audio track {String(sr.audioTrackMaxMin ?? 10)}m</span></div>
      <div className="row wrap">
        <button type="button" className="src-both" onClick={() => { logControlClick('sample-rec-arm-hw', 'both'); remoteTap('sample_record'); void command({ type: 'sample_record_action', action: 'arm' }, (s) => s); }}>SAMPLE RECORD (Arm)</button>
        <button type="button" className="src-both primary" onClick={() => { logControlClick('sample-rec-play-hw', 'both'); remoteTap('play'); void command({ type: 'sample_record_action', action: 'start' }, (s) => s); }}>PLAY (Start)</button>
        <button type="button" className="src-both" onClick={() => { logControlClick('sample-rec-stop-hw', 'both'); remoteTap('stop'); void command({ type: 'sample_record_action', action: 'stop' }, (s) => s); }}>Stop</button>
        <span className="badge">{sr.recording ? 'Recording (model)' : sr.armed ? 'Armed (model)' : 'Idle'}</span>
        <span className="badge" title="Live unit input meter tap unpinned">Meter: unavailable (input tap unpinned)</span>
      </div>
      <div className="row wrap">
        <label className="inline">Input Source
          <select value={String(sr.inputSource ?? 'Rear+USB')} onChange={(e) => sendSr('sr-source', { inputSource: e.target.value })}>
            <option value="Front">Front</option>
            <option value="Rear+USB">Rear + USB</option>
          </select></label>
        <label className="inline">Threshold dB
          <input type="number" min={-60} max={0} value={Number(sr.thresholdDb ?? -36)}
            onChange={(e) => sendSr('sr-thresh', { thresholdDb: Number(e.target.value) || -36 })} /></label>
        <label className="inline">Seq length (bars)
          <input type="number" min={1} max={64} value={Number(sr.seqLengthBars ?? 4)}
            onChange={(e) => sendSr('sr-bars', { seqLengthBars: Number(e.target.value) || 4 })} /></label>
        <label className="inline">Target pad
          <select value={Number(sr.targetPad ?? 1)} onChange={(e) => sendSr('sr-pad', { targetPad: Number(e.target.value) })}>
            {Array.from({ length: 16 }, (_, i) => <option key={i + 1} value={i + 1}>{i + 1}</option>)}
          </select></label>
        <button type="button" className={`src-sampqol toggle${sr.monitor ? ' on' : ''}`}
          onClick={() => sendSr('sr-monitor', { monitor: !sr.monitor })}>Monitor {sr.monitor ? 'on' : 'off'}</button>
        <label className="inline">Input vol
          <input type="number" min={0} max={1} step={0.05} value={Number(sr.inputVolume ?? 0.8)}
            onChange={(e) => sendSr('sr-invol', { inputVolume: Number(e.target.value) || 0.8 })} /></label>
        <label className="inline">Record vol
          <input type="number" min={0} max={1} step={0.05} value={Number(sr.recordVolume ?? 1)}
            onChange={(e) => sendSr('sr-recvol', { recordVolume: Number(e.target.value) || 1 })} /></label>
      </div>
      <div className="row wrap">
        <button type="button" className={`src-sampqol toggle${sr.toSeq ? ' on' : ''}`}
          onClick={() => sendSr('sr-toseq', { toSeq: !sr.toSeq })}>To Seq {sr.toSeq ? 'on' : 'off'}</button>
        <button type="button" className={`src-dfos toggle${sr.looperMetronome ? ' on' : ''}`}
          onClick={() => sendSr('sr-loop-click', { looperMetronome: !sr.looperMetronome })}>Looper metronome</button>
        <button type="button" className={`src-dfos toggle${sr.looperCountIn ? ' on' : ''}`}
          onClick={() => sendSr('sr-loop-countin', { looperCountIn: !sr.looperCountIn })}>Looper count-in</button>
        <label className="inline">Count-in bars
          <select value={Number(sr.looperCountInBars ?? 1)}
            onChange={(e) => sendSr('sr-countin-bars', { looperCountInBars: Number(e.target.value) })}>
            <option value={0}>0 (Off)</option>
            <option value={1}>1 bar</option>
            <option value={2}>2 bars</option>
          </select></label>
        {[0, 1, 2].map((slot) => {
          const fxArr = Array.isArray(sr.inputFx) ? (sr.inputFx as string[]) : [];
          return (
            <label key={slot} className="inline">Input FX {slot + 1}
              <select value={String(fxArr[slot] ?? 'None')}
                onChange={(e) => {
                  const next = [fxArr[0] ?? 'None', fxArr[1] ?? 'None', fxArr[2] ?? 'None'];
                  next[slot] = e.target.value;
                  sendSr(`sr-inputfx-${slot + 1}`, { inputFx: next });
                }}>
                {['None', 'Comp', 'EQ', 'HPF', 'LPF', 'Saturation', 'Gate', 'Reverb', 'Delay'].map((p) => (
                  <option key={p} value={p}>{p}</option>
                ))}
              </select>
            </label>
          );
        })}
        <button type="button" className="src-dfos" onClick={() => { logControlClick('sr-flatten', 'dfos'); void command({ type: 'sample_record_action', action: 'flatten' }, (s) => s); }}>Flatten (4-loop Looper)</button>
        <button type="button" className="src-sampqol" onClick={() => { logControlClick('sr-keep', 'sampqol'); void command({ type: 'sample_record_action', action: 'keep' }, (s) => s); }}>Keep</button>
        <button type="button" className="src-sampqol danger" onClick={() => {
          if (!window.confirm('Discard recorded sample take?')) return;
          logControlClick('sr-discard', 'sampqol');
          void command({ type: 'sample_record_action', action: 'discard', confirm: true }, (s) => s);
        }}>Discard</button>
      </div>
      <p className="muted">Status: SAMPLE RECORD/PLAY/STOP use real surface triggers; Input FX 1–3, To Seq, 4-loop looper merged passes, Rear+USB, skip-back 40s, 10m audio track & Keep/Discard/Flatten state persist in shared model/sidecar (unit audio recorder hook unpinned).</p>
    </section>
  );
}

export function SeqRecordPanel() {
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const remoteTap = useStore((s) => s.remoteTap);
  const qr = recObj(state.wingman0336.seqRecord);
  const overdub = qr.overdubNewTrack === true;
  const tracksFullState = String(qr.tracksFullState ?? 'idle');
  const [passNotes, setPassNotes] = useState(4);
  const [projectNameDraft, setProjectNameDraft] = useState('');

  return (
    <section className="panel" aria-label="Seq Record">
      <div className="panel-head"><h2>Seq Record</h2>
        <span className="muted">SEQ RECORD arms · PLAY starts · SEQ RECORD again stops rec & keeps playing · STOP stops playback</span></div>
      <div className="row wrap">
        <button type="button" className="src-both" onClick={() => { logControlClick('seqrec-hw', 'both'); remoteTap('seq_record'); }}>SEQ RECORD (Arm / Drop-out)</button>
        <button type="button" className="src-both primary" onClick={() => { logControlClick('seqrec-play-hw', 'both'); remoteTap('play'); }}>PLAY (Start)</button>
        <button type="button" className="src-both" onClick={() => { logControlClick('seqrec-stop-hw', 'both'); remoteTap('stop'); }}>STOP (Stop playback)</button>
      </div>
      <div className="row wrap">
        <button type="button" className={`src-sampqol toggle${overdub ? ' on' : ''}`}
          aria-pressed={overdub}
          onClick={() => { logControlClick('seqrec-overdub-b1', 'sampqol'); void command({ type: 'toggle_overdub_new_track', enabled: !overdub }, (s) => s); }}>
          Overdub into new track (SHIFT+B1): {overdub ? 'ON' : 'OFF (default)'}</button>
        <label className="inline">Pass notes count
          <input type="number" min={0} max={64} value={passNotes} onChange={(e) => setPassNotes(Math.max(0, Number(e.target.value) || 0))} style={{ width: '4.5rem' }} /></label>
        <button type="button" className="src-sampqol" onClick={() => {
          logControlClick('seqrec-finish-pass', 'sampqol');
          void command({ type: 'finish_overdub_pass', notesRecorded: passNotes }, (s) => s);
        }}>End overdub pass ({passNotes === 0 ? 'empty = no new track' : `${passNotes} notes -> copied name+num`})</button>
      </div>
      {tracksFullState === 'prompt' && (
        <div className="callout" role="alert">
          <strong>Tracks Full (64/64) — choose action (no overwrite option; overlay B1/B2/B3):</strong>
          <div className="row wrap">
            <button type="button" className="src-sampqol" onClick={() => { logControlClick('tracks-full-b1', 'sampqol'); void command({ type: 'tracks_full_choice', choice: 'keep-current' }, (s) => s); }}>B1 Keep current</button>
            <button type="button" className="src-sampqol" onClick={() => { logControlClick('tracks-full-b2', 'sampqol'); void command({ type: 'tracks_full_choice', choice: 'stop' }, (s) => s); }}>B2 Stop</button>
            <button type="button" className="src-sampqol" onClick={() => { logControlClick('tracks-full-b3', 'sampqol'); void command({ type: 'tracks_full_choice', choice: 'new-sequence' }, (s) => s); }}>B3 New sequence</button>
          </div>
        </div>
      )}
      <div className="row wrap">
        <button type="button" className={`src-dfos toggle${qr.trackMuteStaysOpen !== false ? ' on' : ''}`}
          onClick={() => { logControlClick('seqrec-mute-open', 'dfos'); void command({ type: 'set_seq_record', trackMuteStaysOpen: !(qr.trackMuteStaysOpen !== false) }, (s) => s); }}>
          Track Mute stays open: {qr.trackMuteStaysOpen !== false ? 'on' : 'off'}</button>
        <button type="button" className={`src-dfos toggle${qr.perSeqMuteRecall !== false ? ' on' : ''}`}
          onClick={() => { logControlClick('seqrec-mute-recall', 'dfos'); void command({ type: 'set_seq_record', perSeqMuteRecall: !(qr.perSeqMuteRecall !== false) }, (s) => s); }}>
          Per-sequence mute recall: {qr.perSeqMuteRecall !== false ? 'on' : 'off'}</button>
        <label className="inline">Note Repeat
          <select value={String(qr.noteRepeatRate ?? '1/16')}
            onChange={(e) => { logControlClick('seqrec-note-repeat', 'both'); void command({ type: 'set_seq_record', noteRepeatRate: e.target.value }, (s) => s); }}>
            {['1/4', '1/8', '1/8T', '1/16', '1/16T', '1/32'].map((r) => <option key={r} value={r}>{r}</option>)}
          </select></label>
        <input
          type="text"
          aria-label="Project name"
          placeholder="Project name"
          value={projectNameDraft}
          onChange={(e) => setProjectNameDraft(e.target.value)}
        />
        <button type="button" className="src-sampqol"
          onClick={() => {
            logControlClick('seqrec-save-project', 'sampqol');
            void command({
              type: 'save_project',
              projectName: projectNameDraft.trim() || undefined,
            }, (s) => s);
          }}>
          Save Sidecar</button>
      </div>
      <p className="muted">Status: Holding SHIFT reveals SHIFT+B1 status in Companion header; Overdub rule (default off, empty pass = no new track, copied name+num, Tracks-full B1/B2/B3 without overwrite) runs in shared model & sidecar (`seq-record.overdub-overlay` unit hook unpinned).</p>
    </section>
  );
}

export function FilePanel() {
  return <FileExplorerPanel />;
}

export function DebugBlackBoxPanel() {
  const state = useStore((s) => s.state);
  const unitUrl = useStore((s) => s.unitUrl);
  const helperStatus = useStore((s) => s.helperStatus);
  const [unitBb, setUnitBb] = useState<Record<string, unknown> | null>(null);
  const [, force] = useState(0);
  const entries = blackboxActions.slice(-50);

  const refreshUnitBb = () => {
    force((n) => n + 1);
    void fetchDebugBlackBox(unitUrl).then(setUnitBb).catch(() => setUnitBb(null));
  };

  const bundle = () => {
    const body = JSON.stringify({
      companion: COMPANION_VERSION,
      firmware: state.unit.firmware,
      modVersion: state.unit.modVersion,
      buildFingerprint: state.blackbox.buildFingerprint,
      helper: helperStatus,
      unitBlackbox: unitBb ?? state.blackbox,
      deviceSnapshot: {
        companionPage: state.companionPage,
        mpcPage: state.mpcPage,
        mpcMode: state.mpcMode,
        padBank: state.padBank,
        feedback: state.feedback,
      },
      actions: blackboxActions,
      secretsIncluded: false,
      projectAudioIncluded: false,
    }, null, 2);
    const url = URL.createObjectURL(new Blob([body], { type: 'application/json' }));
    const a = document.createElement('a');
    a.href = url; a.download = `wingman-bug-bundle-${COMPANION_VERSION}.json`; a.click();
    URL.revokeObjectURL(url);
  };

  return (
    <section className="panel" aria-label="Debug Black Box">
      <div className="panel-head"><h2>Debug Black Box</h2>
        <span className="muted">last {entries.length}/500 actions · drop {state.blackbox.audioDropouts} · slow {state.blackbox.slowActionsCount} (max {Math.round(state.blackbox.maxActionMs)}ms)</span></div>
      <div className="row wrap">
        <button type="button" onClick={refreshUnitBb}>Refresh unit telemetry</button>
        <button type="button" onClick={bundle}>One-click bug bundle</button>
        <button type="button" onClick={() => { blackboxPush({ at: Date.now(), command: 'manual-reload', ok: true, sourceColor: 'core' }); window.location.reload(); }}>Safe reload</button>
        <button type="button" onClick={() => {
          if (!window.confirm('Request safe Wingman service recovery restart marker?')) return;
          void requestSafeServiceRestart(unitUrl).catch(() => undefined);
        }}>Safe service restart</button>
      </div>
      <p className="muted">
        Fingerprint: <code>{state.blackbox.buildFingerprint}</code> · Dropouts: {state.blackbox.audioDropouts} ·
        Slow actions (&ge;50ms): {state.blackbox.slowActionsCount} ({state.blackbox.lastSlowAction || 'none'}) ·
        Crash dumps (max 5 minidumps; stock app crash marker only; no core/memory dumps; no passwords/tokens/audio).
      </p>
      <ul className="file-list" aria-label="Recent actions">
        {entries.length === 0 && <li className="muted">No actions recorded yet.</li>}
        {[...entries].reverse().map((e, i) => (
          <li key={i} className="row wrap">
            <span className="muted">{new Date(e.at).toLocaleTimeString()}</span>
            <code>{e.command}</code>
            {e.sourceColor && <span className="badge">{e.sourceColor}{e.sourceId ? `:${e.sourceId}` : ''}</span>}
            {typeof e.durationMs === 'number' && <span className={e.slow ? 'badge warn-badge' : 'badge'}>{e.durationMs}ms</span>}
            <span className={e.ok ? 'badge ok' : 'badge warn-badge'}>{e.ok ? 'ok' : (e.error ?? 'failed')}</span>
          </li>
        ))}
      </ul>
    </section>
  );
}
