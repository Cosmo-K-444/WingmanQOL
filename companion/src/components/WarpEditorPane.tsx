import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import Knob from './Knob';
import { KitButton, KitDialog } from './kit';
import { downloadFileBytes, uploadFileWithProgress } from '../api';
import {
  DEFAULT_FORMANT_WARP,
  QUANTIZE_GRIDS,
  decodeWavBuffer,
  detectTransientsFromPcm,
  encodeWav16,
  gridFractionsInBar,
  snapFrameToGrid,
  type DecodedWav,
  type FormantWarpSettings,
  type PinnedWarpMarker,
  type QuantizeGridId,
  type WarpEngineId,
  type WarpMode,
} from '../warp/types';
import { playWarpPreview, renderWarpWasm, stopWarpPreview } from '../warp/warpClient';

const GRID_LABELS: Record<QuantizeGridId, string> = {
  '1/4': '1/4',
  '1/8': '1/8',
  '1/8T': '1/8T',
  '1/8+1/8T': '1/8 + 1/8T',
  '1/16': '1/16',
  '1/16T': '1/16T',
  '1/16+1/16T': '1/16 + 1/16T',
  '1/32': '1/32',
};

function normalizeUploadTarget(rawPath: string): { root: 'card' | 'internal'; rel: string } | { error: string } {
  const cleaned = rawPath.replace(/\\/g, '/').trim();
  if (!cleaned) return { error: 'Sample path is empty.' };
  if (cleaned.startsWith('/data/')) {
    return { root: 'internal', rel: cleaned.slice('/data/'.length).replace(/^\/+/, '') };
  }
  const sdMatch = cleaned.match(/^\/(?:media|mnt)\/[^/]+\/(.+)$/);
  if (sdMatch) {
    return { root: 'card', rel: sdMatch[1] };
  }
  if (cleaned.startsWith('/')) {
    return { error: `Cannot normalize absolute path for upload: ${cleaned}` };
  }
  const rel = cleaned.replace(/^\/+/, '');
  if (rel.startsWith('content/')) {
    return { root: 'internal', rel };
  }
  return { root: 'card', rel };
}

export interface WarpEditorPaneProps {
  unitUrl: string;
  sampleName: string;
  samplePath: string;
  projectBpm: number;
  engine: WarpEngineId;
  initialSettings?: Partial<FormantWarpSettings>;
  onPersist: (next: FormantWarpSettings) => void;
  onReplaced: (samplePath: string, message: string) => void;
  onClose: () => void;
  onNote: (msg: string) => void;
}

export function WarpEditorPane({
  unitUrl,
  sampleName,
  samplePath,
  projectBpm,
  engine,
  initialSettings,
  onPersist,
  onReplaced,
  onClose,
  onNote,
}: WarpEditorPaneProps) {
  const [settings, setSettings] = useState<FormantWarpSettings>(() => ({
    mode: initialSettings?.mode ?? DEFAULT_FORMANT_WARP.mode,
    formants: initialSettings?.formants ?? DEFAULT_FORMANT_WARP.formants,
    bpm: initialSettings?.bpm ?? Math.round(projectBpm || 120),
    pitchSt: initialSettings?.pitchSt ?? DEFAULT_FORMANT_WARP.pitchSt,
    quantizeGrid: initialSettings?.quantizeGrid ?? DEFAULT_FORMANT_WARP.quantizeGrid,
    amountPct: initialSettings?.amountPct ?? DEFAULT_FORMANT_WARP.amountPct,
    pinnedMarkers: Array.isArray(initialSettings?.pinnedMarkers) ? initialSettings.pinnedMarkers : [],
  }));

  const [wav, setWav] = useState<DecodedWav | null>(null);
  const [loading, setLoading] = useState(false);
  const [rendering, setRendering] = useState(false);
  const [previewPlaying, setPreviewPlaying] = useState(false);
  const [error, setError] = useState('');
  const [status, setStatus] = useState('');
  const [replaceOpen, setReplaceOpen] = useState(false);
  const [draggingId, setDraggingId] = useState<string | null>(null);
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const dragWrapRef = useRef<HTMLDivElement | null>(null);

  // Sync settings when switching pads while Warp pane stays open.
  useEffect(() => {
    stopWarpPreview();
    setPreviewPlaying(false);
    setSettings({
      mode: initialSettings?.mode ?? DEFAULT_FORMANT_WARP.mode,
      formants: initialSettings?.formants ?? DEFAULT_FORMANT_WARP.formants,
      bpm: initialSettings?.bpm ?? Math.round(projectBpm || 120),
      pitchSt: initialSettings?.pitchSt ?? DEFAULT_FORMANT_WARP.pitchSt,
      quantizeGrid: initialSettings?.quantizeGrid ?? DEFAULT_FORMANT_WARP.quantizeGrid,
      amountPct: initialSettings?.amountPct ?? DEFAULT_FORMANT_WARP.amountPct,
      pinnedMarkers: Array.isArray(initialSettings?.pinnedMarkers) ? initialSettings.pinnedMarkers : [],
    });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [samplePath]);

  const updateSettings = useCallback((patch: Partial<FormantWarpSettings>) => {
    setSettings((prev) => {
      const next = { ...prev, ...patch };
      onPersist(next);
      return next;
    });
  }, [onPersist]);

  // Load WAV bytes directly from unit for local WASM rendering & accurate PCM header info.
  useEffect(() => {
    if (!samplePath) {
      setWav(null);
      setError('No sample loaded on this pad.');
      return;
    }
    if (!samplePath.toLowerCase().endsWith('.wav')) {
      setWav(null);
      setError('Formant Warp supports WAV files only.');
      return;
    }
    let alive = true;
    setLoading(true);
    setError('');
    setStatus('Loading WAV…');
    const target = normalizeUploadTarget(samplePath);
    const dlPath = 'error' in target ? samplePath : target.rel;
    const dlRoot = 'error' in target ? (samplePath.startsWith('content/') ? 'internal' : 'card') : target.root;
    void downloadFileBytes(unitUrl, dlPath, dlRoot)
      .then((buf) => {
        if (!alive) return;
        const decoded = decodeWavBuffer(buf);
        setWav(decoded);
        setStatus('');
      })
      .catch((e) => {
        if (!alive) return;
        setWav(null);
        setError(e instanceof Error ? e.message : 'Failed to load WAV.');
        setStatus('');
      })
      .finally(() => {
        if (alive) setLoading(false);
      });
    return () => { alive = false; };
  }, [unitUrl, samplePath]);

  useEffect(() => () => stopWarpPreview(), []);

  const autoTransients = useMemo(
    () => (wav ? detectTransientsFromPcm(wav, 0.35, 60) : []),
    [wav],
  );

  const totalBars = useMemo(() => {
    if (!wav) return 4;
    const safeBpm = Math.max(20, Math.min(300, settings.bpm || 120));
    const barFrames = (wav.sampleRate * 60 * 4) / safeBpm;
    return Math.max(1, wav.frames / Math.max(1, barFrames));
  }, [wav, settings.bpm]);

  // Draw waveform, vertical quantize grid lines, and grey auto-transient triangles.
  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const w = canvas.width;
    const h = canvas.height;
    ctx.clearRect(0, 0, w, h);
    ctx.fillStyle = '#14171d';
    ctx.fillRect(0, 0, w, h);

    if (!wav || wav.frames === 0) return;

    // Vertical grid lines matching selected note & BPM
    const fracs = gridFractionsInBar(settings.quantizeGrid);
    const barCount = Math.ceil(totalBars);
    for (let b = 0; b <= barCount; b++) {
      for (const f of fracs) {
        const barPos = b + f;
        if (barPos > totalBars) break;
        const x = (barPos / totalBars) * w;
        const isBar = f === 0;
        const isBeat = Math.abs(f * 4 - Math.round(f * 4)) < 1e-4;
        ctx.strokeStyle = isBar
          ? 'rgba(255,255,255,0.22)'
          : isBeat
            ? 'rgba(255,255,255,0.10)'
            : 'rgba(255,255,255,0.05)';
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(x, 0);
        ctx.lineTo(x, h);
        ctx.stroke();
      }
    }

    // Waveform peaks
    const mid = h / 2;
    ctx.fillStyle = '#d8e4f5';
    const framesPerPx = wav.frames / w;
    for (let x = 0; x < w; x++) {
      const start = Math.floor(x * framesPerPx);
      const end = Math.min(wav.frames, Math.max(start + 1, Math.floor((x + 1) * framesPerPx)));
      let peak = 0;
      const step = Math.max(1, Math.floor((end - start) / 16));
      for (let f = start; f < end; f += step) {
        let s = 0;
        for (let c = 0; c < wav.channels; c++) {
          s += Math.abs(wav.interleaved[f * wav.channels + c]);
        }
        s /= wav.channels;
        if (s > peak) peak = s;
      }
      const bh = Math.max(1, peak * h * 0.86);
      ctx.fillRect(x, mid - bh / 2, 1, bh);
    }

    // Grey downward auto-transient triangles
    ctx.fillStyle = '#8b93a2';
    for (const frame of autoTransients) {
      const x = (frame / wav.frames) * w;
      ctx.beginPath();
      ctx.moveTo(x - 4, 0);
      ctx.lineTo(x + 4, 0);
      ctx.lineTo(x, 7);
      ctx.closePath();
      ctx.fill();
    }
  }, [wav, settings.quantizeGrid, totalBars, autoTransients]);

  const applyQuantize = () => {
    if (!wav) return;
    const amt = Math.max(0, Math.min(1, settings.amountPct / 100));
    const srcList = settings.pinnedMarkers.length > 0
      ? settings.pinnedMarkers.map((m) => m.srcFrame)
      : autoTransients;
    if (srcList.length === 0) {
      setStatus('No transients detected to quantize.');
      return;
    }
    const next: PinnedWarpMarker[] = [];
    let prevSrc = -1;
    let prevDst = -1;
    srcList.forEach((src, i) => {
      if (src <= prevSrc) return;
      const snapped = snapFrameToGrid(src, wav.sampleRate, settings.bpm, settings.quantizeGrid);
      let dst = Math.round(src + (snapped - src) * amt);
      dst = Math.max(prevDst + 1, Math.min(wav.frames - 1, dst));
      next.push({
        id: settings.pinnedMarkers[i]?.id ?? `wm-${i}-${src}`,
        srcFrame: src,
        dstFrame: dst,
      });
      prevSrc = src;
      prevDst = dst;
    });
    updateSettings({ pinnedMarkers: next });
    setStatus(`Quantized ${next.length} marker(s) to ${GRID_LABELS[settings.quantizeGrid]} at ${Math.round(settings.amountPct)}%.`);
  };

  const addMarkerAtClientX = (clientX: number) => {
    if (!wav || !dragWrapRef.current) return;
    const rect = dragWrapRef.current.getBoundingClientRect();
    const frac = Math.max(0.005, Math.min(0.995, (clientX - rect.left) / Math.max(1, rect.width)));
    const frame = Math.round(frac * wav.frames);
    // Avoid overlapping an existing marker
    if (settings.pinnedMarkers.some((m) => Math.abs(m.dstFrame - frame) < wav.sampleRate * 0.015)) return;
    const next = [
      ...settings.pinnedMarkers,
      { id: `wm-${Date.now()}-${frame}`, srcFrame: frame, dstFrame: frame },
    ].sort((a, b) => a.srcFrame - b.srcFrame);
    updateSettings({ pinnedMarkers: next });
  };

  // Drag orange marker horizontally with strict monotonic ordering; Shift-drag bypasses grid snap.
  useEffect(() => {
    if (!draggingId || !wav) return;
    const onMove = (e: PointerEvent) => {
      const wrap = dragWrapRef.current;
      if (!wrap) return;
      const rect = wrap.getBoundingClientRect();
      const frac = Math.max(0, Math.min(1, (e.clientX - rect.left) / Math.max(1, rect.width)));
      let targetFrame = Math.round(frac * wav.frames);
      if (!e.shiftKey) {
        targetFrame = snapFrameToGrid(targetFrame, wav.sampleRate, settings.bpm, settings.quantizeGrid);
      }
      setSettings((prev) => {
        const idx = prev.pinnedMarkers.findIndex((m) => m.id === draggingId);
        if (idx < 0) return prev;
        const minDst = idx > 0 ? prev.pinnedMarkers[idx - 1].dstFrame + 16 : 16;
        const maxDst = idx < prev.pinnedMarkers.length - 1
          ? prev.pinnedMarkers[idx + 1].dstFrame - 16
          : wav.frames - 16;
        const clamped = Math.max(minDst, Math.min(maxDst, targetFrame));
        const nextMarkers = prev.pinnedMarkers.map((m) =>
          m.id === draggingId ? { ...m, dstFrame: clamped } : m,
        );
        return { ...prev, pinnedMarkers: nextMarkers };
      });
    };
    const onUp = () => {
      setDraggingId(null);
      setSettings((cur) => {
        onPersist(cur);
        return cur;
      });
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    return () => {
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', onUp);
    };
  }, [draggingId, wav, settings.bpm, settings.quantizeGrid, onPersist]);

  const handlePreview = async () => {
    if (previewPlaying) {
      stopWarpPreview();
      setPreviewPlaying(false);
      return;
    }
    if (!wav) return;
    setRendering(true);
    setError('');
    setStatus(`Rendering local WASM preview (${engine === 'signalsmith' ? 'Signalsmith' : 'Rubber Band R3'})…`);
    try {
      const res = await renderWarpWasm(wav, engine, projectBpm, settings);
      playWarpPreview(res.outInterleaved, res.outFrames, wav.channels, wav.sampleRate);
      setPreviewPlaying(true);
      setStatus(`Preview (${res.elapsedMs} ms, no card write).`);
    } catch (e) {
      setError(e instanceof Error ? e.message : 'WASM preview failed.');
      setStatus('');
    } finally {
      setRendering(false);
    }
  };

  const handleReplaceConfirm = async () => {
    setReplaceOpen(false);
    if (!wav) return;
    const target = normalizeUploadTarget(samplePath);
    if ('error' in target) {
      setError(target.error);
      return;
    }
    setRendering(true);
    setError('');
    setStatus('Rendering WASM WAV for upload…');
    try {
      const res = await renderWarpWasm(wav, engine, projectBpm, settings);
      const blob = encodeWav16(res.outInterleaved, res.outFrames, wav.channels, wav.sampleRate);
      setStatus('Uploading (snapshot backup + atomic rename)…');
      const { promise } = uploadFileWithProgress(
        unitUrl,
        target.root,
        target.rel,
        blob,
        (sent, total) => setStatus(`Uploading ${Math.round((sent / Math.max(1, total)) * 100)}%…`),
      );
      await promise;
      setStatus('');
      onReplaced(
        samplePath,
        `Replaced ${sampleName || target.rel} (snapshot backed up in WingmanQOL/snapshots/). Reload sample or project on MPC Sample if it still holds the old WAV in RAM.`,
      );
      // Reload decoded WAV so waveform & markers reflect the replaced file.
      const fresh = await downloadFileBytes(unitUrl, target.rel, target.root);
      setWav(decodeWavBuffer(fresh));
    } catch (e) {
      setError(e instanceof Error ? e.message : 'Replace upload failed.');
      setStatus('');
    } finally {
      setRendering(false);
    }
  };

  // Ruler beat labels (1, 1.2, 1.3, 1.4, 2, ...)
  const rulerTicks = useMemo(() => {
    const out: { label: string; pct: number; isBar: boolean }[] = [];
    const barCount = Math.ceil(totalBars);
    const maxLabels = barCount > 8 ? barCount : barCount * 4;
    const stepBeats = maxLabels > 32 ? 4 : 1;
    for (let beat = 0; beat < barCount * 4; beat += stepBeats) {
      const barPos = beat / 4;
      if (barPos > totalBars) break;
      const bNum = Math.floor(beat / 4) + 1;
      const bSub = (beat % 4) + 1;
      out.push({
        label: bSub === 1 ? String(bNum) : `${bNum}.${bSub}`,
        pct: (barPos / totalBars) * 100,
        isBar: bSub === 1,
      });
    }
    return out;
  }, [totalBars]);

  const formantsDisabled = settings.mode !== 'formant' || settings.pitchSt === 0;

  return (
    <div className="warp-editor-shell" role="region" aria-label="Formant Warp Editor">
      {/* Left compact Warp & Quantize strip (~175px) */}
      <aside className="warp-editor-strip">
        <div className="warp-strip-head">
          <span className="warp-strip-title">Warp ({engine === 'signalsmith' ? 'Signalsmith' : 'R3'})</span>
          <button type="button" className="warp-close-btn" onClick={onClose} title="Return to waveform">✕</button>
        </div>

        <label className="warp-field">
          <span>Mode</span>
          <select
            aria-label="Warp mode"
            value={settings.mode}
            onChange={(e) => updateSettings({ mode: e.target.value as WarpMode })}
          >
            <option value="standard">Standard</option>
            <option value="formant">Formant</option>
            <option value="repitch">Re-Pitch</option>
          </select>
        </label>

        <div className={`warp-field${formantsDisabled ? ' disabled' : ''}`}>
          <span>Formants <strong>{Math.round(settings.formants)}%</strong></span>
          <input
            type="range"
            aria-label="Formants"
            min={0}
            max={100}
            step={1}
            disabled={formantsDisabled}
            value={settings.formants}
            onChange={(e) => updateSettings({ formants: Number(e.target.value) })}
          />
        </div>

        <div className="warp-field">
          <span>BPM</span>
          <div className="warp-bpm-row">
            <input
              type="number"
              aria-label="Target BPM"
              min={20}
              max={300}
              step={1}
              value={settings.bpm}
              onChange={(e) => updateSettings({ bpm: Math.max(20, Math.min(300, Number(e.target.value) || 120)) })}
            />
            <button
              type="button"
              className="warp-mini-btn"
              onClick={() => updateSettings({ bpm: Math.max(20, Math.round(settings.bpm / 2)) })}
            >
              /2
            </button>
            <button
              type="button"
              className="warp-mini-btn"
              onClick={() => updateSettings({ bpm: Math.min(300, Math.round(settings.bpm * 2)) })}
            >
              ×2
            </button>
          </div>
        </div>

        <div className="warp-knobs-row">
          <Knob
            label="Pitch"
            sizePx={30}
            tone="panel"
            bipolar
            value={settings.pitchSt}
            min={-24}
            max={24}
            step={1}
            defaultValue={0}
            format={(v) => `${v > 0 ? '+' : ''}${Math.round(v)}st`}
            onChange={(v) => updateSettings({ pitchSt: Math.round(v) })}
          />
          <Knob
            label="Amount"
            sizePx={30}
            tone="panel"
            value={settings.amountPct}
            min={0}
            max={100}
            step={1}
            defaultValue={100}
            format={(v) => `${Math.round(v)}%`}
            onChange={(v) => updateSettings({ amountPct: Math.round(v) })}
          />
        </div>

        <label className="warp-field">
          <span>Quantize Grid</span>
          <select
            aria-label="Quantize Grid"
            value={settings.quantizeGrid}
            onChange={(e) => updateSettings({ quantizeGrid: e.target.value as QuantizeGridId })}
          >
            {QUANTIZE_GRIDS.map((g) => (
              <option key={g} value={g}>{GRID_LABELS[g]}</option>
            ))}
          </select>
        </label>

        <button
          type="button"
          className="warp-apply-btn"
          disabled={!wav || rendering}
          onClick={applyQuantize}
        >
          Apply
        </button>
      </aside>

      {/* Right waveform pane */}
      <div className="warp-editor-main">
        <div className="warp-info-strip">
          <span className="warp-info-name">{sampleName || samplePath || 'Empty'}</span>
          {wav ? (
            <span className="warp-info-meta">
              {wav.sampleRate} Hz · {wav.bitsPerSample}-bit · {wav.channels === 1 ? 'Mono' : `${wav.channels}ch`}
            </span>
          ) : (
            <span className="warp-info-meta">{loading ? 'Loading…' : '—'}</span>
          )}
        </div>

        <div
          className="warp-ruler"
          title="Double-click ruler to add an orange warp marker"
          onDoubleClick={(e) => addMarkerAtClientX(e.clientX)}
        >
          {rulerTicks.map((t, i) => (
            <span
              key={i}
              className={`warp-ruler-tick${t.isBar ? ' bar' : ''}`}
              style={{ left: `${t.pct}%` }}
            >
              {t.label}
            </span>
          ))}
        </div>

        <div ref={dragWrapRef} className="warp-canvas-wrap">
          <canvas ref={canvasRef} width={680} height={110} className="warp-canvas" />
          {wav && settings.pinnedMarkers.map((m) => {
            const leftPct = (m.dstFrame / Math.max(1, wav.frames)) * 100;
            return (
              <div
                key={m.id}
                className={`warp-marker-pin${draggingId === m.id ? ' dragging' : ''}`}
                style={{ left: `${leftPct}%` }}
                title="Drag to re-time (Shift-drag off-grid). Double-click to remove."
                onPointerDown={(e) => {
                  e.stopPropagation();
                  setDraggingId(m.id);
                }}
                onDoubleClick={(e) => {
                  e.stopPropagation();
                  updateSettings({
                    pinnedMarkers: settings.pinnedMarkers.filter((x) => x.id !== m.id),
                  });
                }}
              >
                <span className="warp-marker-flag" />
              </div>
            );
          })}
        </div>

        <div className="warp-bottom-bar">
          <div className="warp-bottom-btns">
            <button
              type="button"
              className="pad-sample-btn-green"
              disabled={!wav || rendering}
              onClick={() => void handlePreview()}
            >
              {previewPlaying ? 'Stop' : 'Preview'}
            </button>
            <button
              type="button"
              className="pad-sample-btn-blue"
              disabled={settings.pinnedMarkers.length === 0}
              onClick={() => {
                updateSettings({ pinnedMarkers: [] });
                onNote('Warp markers cleared.');
              }}
            >
              Reset Markers
            </button>
            <button
              type="button"
              className="pad-sample-btn-orange"
              disabled={!wav || rendering}
              onClick={() => setReplaceOpen(true)}
            >
              Replace Sample
            </button>
          </div>
          <span className="warp-status-msg" role={error ? 'alert' : 'status'}>
            {error ? <span className="warp-err-text">{error}</span> : status}
          </span>
        </div>
      </div>

      <KitDialog
        open={replaceOpen}
        title="Replace original sample with WASM-warped WAV?"
        onClose={() => setReplaceOpen(false)}
      >
        <p className="muted">
          Mode: <strong>{settings.mode}</strong>
          {settings.mode === 'formant' ? ` (Formants ${Math.round(settings.formants)}%)` : ''}
          {' '}· BPM: <strong>{settings.bpm}</strong> · Pitch: <strong>{settings.pitchSt > 0 ? '+' : ''}{settings.pitchSt} st</strong>
          <br />
          Engine: <strong>{engine}</strong> · Markers: <strong>{settings.pinnedMarkers.length}</strong>
          <br />
          Target: <code>{samplePath}</code>
          <br />
          Uploads via <code>/api/files/upload</code> with snapshot backup in <code>WingmanQOL/snapshots/</code> and atomic rename.
          Stock MPC Sample may need a sample or project reload if it still holds the old WAV in RAM.
        </p>
        <div className="row" style={{ justifyContent: 'flex-end', gap: 8, marginTop: 12 }}>
          <KitButton variant="normal" onClick={() => setReplaceOpen(false)}>Cancel</KitButton>
          <KitButton variant="primary" onClick={() => void handleReplaceConfirm()}>Replace Sample</KitButton>
        </div>
      </KitDialog>
    </div>
  );
}
