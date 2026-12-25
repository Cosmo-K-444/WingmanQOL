import { Fragment, useEffect, useRef, useState } from 'react';
import { useStore } from '../store';
import { probeSampleFile } from '../api';
import { auditionSample, previewPitch } from '../audio';
import { NOTE_NAMES, PAD_PITCH, pitchName, type Note } from '../types';
import Knob from './Knob';
import { WarpEditorPane } from './WarpEditorPane';
import type { FormantWarpSettings, WarpEngineId } from '../warp/types';

const clamp = (v: number, lo: number, hi: number) => Math.max(lo, Math.min(hi, v));
const pct = (v: number) => `${(v * 100).toFixed(1)}%`;
const sec = (v: number) => `${v.toFixed(2)}s`;

function useSequenceSteps() {
  const bars = useStore((s) => s.state.transport.bars);
  return { bars, steps: bars * 16 };
}

/* ------------------------------------------------------------------ */
/* Command result banner (plain sent status)                          */
/* ------------------------------------------------------------------ */

export function AppliedBanner() {
  const result = useStore((s) => s.lastResult);
  const dismiss = useStore((s) => s.dismissResult);
  if (!result || result.ok) return null;
  const kind = 'error';
  const headline = `Failed: ${result.command}`;
  const detail = [result.error ?? result.reason, result.warning].filter(Boolean).join(' ');
  return (
    <div className={`applied-banner ${kind}`} role="status" aria-live="polite">
      <span><strong>{headline}.</strong>{detail ? ` ${detail}` : ''}</span>
      <button type="button" className="banner-dismiss" onClick={dismiss} aria-label="Dismiss command result">×</button>
    </div>
  );
}

/* ------------------------------------------------------------------ */
/* F01 exploded track view + F02 drag-and-drop notes / track actions   */
/* ------------------------------------------------------------------ */

export function TrackViewPanel() {
  const tracks = useStore((s) => s.state.tracks);
  const pads = useStore((s) => s.state.pads);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  const setTrack = useStore((s) => s.setTrack);
  const renameTrack = useStore((s) => s.renameTrack);
  const duplicateTrack = useStore((s) => s.duplicateTrack);
  const clearTrack = useStore((s) => s.clearTrack);
  const moveNote = useStore((s) => s.moveNote);
  const removeNote = useStore((s) => s.removeNote);
  const { bars, steps: seqSteps } = useSequenceSteps();

  const track = tracks.find((t) => t.id === selectedTrack) ?? tracks[0];
  const [nameDraft, setNameDraft] = useState(track?.name ?? '');
  const [steps, setSteps] = useState(64);
  const [zoom, setZoom] = useState(1);
  const [picked, setPicked] = useState<string | null>(null);
  const dragId = useRef<string | null>(null);

  useEffect(() => { setNameDraft(track?.name ?? ''); setPicked(null); }, [track?.id, track?.name]);
  useEffect(() => { setSteps(clamp(seqSteps, 16, 128)); }, [seqSteps]);

  if (!track) return null;
  const trackIndex = tracks.findIndex((t) => t.id === track.id);
  const prevTrack = tracks[(trackIndex + tracks.length - 1) % tracks.length];
  const nextTrack = tracks[(trackIndex + 1) % tracks.length];
  const pickedNote = track.notes.find((n) => n.id === picked) ?? null;

  const dropOnLane = (pad: number) => (e: React.DragEvent<HTMLDivElement>) => {
    e.preventDefault();
    const id = dragId.current ?? e.dataTransfer.getData('text/plain');
    if (!id) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const step = clamp(Math.floor(((e.clientX - rect.left) / rect.width) * steps), 0, steps - 1);
    moveNote(track.id, id, step, pad);
    dragId.current = null;
    setPicked(null);
  };

  const clickLane = (pad: number) => (e: React.MouseEvent<HTMLDivElement>) => {
    if (!pickedNote) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const step = clamp(Math.floor(((e.clientX - rect.left) / rect.width) * steps), 0, steps - 1);
    moveNote(track.id, pickedNote.id, step, pad);
    setPicked(null);
  };

  return (
    <section className="panel" aria-label="Tracks">
      <div className="panel-head">
        <h2>Tracks</h2>
        <span className="muted">F01 exploded view · {tracks.length} tracks · click a row to switch</span>
      </div>

      <div className="row wrap track-switch">
        <button type="button" onClick={() => selectTrack(prevTrack.id)} aria-label="Previous track">← Prev</button>
        <label className="inline">Track
          <select value={track.id} onChange={(e) => selectTrack(Number(e.target.value))}>
            {tracks.map((t) => <option key={t.id} value={t.id}>{t.id}. {t.name} ({t.notes.length} notes)</option>)}
          </select>
        </label>
        <button type="button" onClick={() => selectTrack(nextTrack.id)} aria-label="Next track">Next →</button>
      </div>

      <div className="track-list" role="list" aria-label="All tracks">
        {tracks.map((t) => (
          <div key={t.id} role="listitem" className={`track-row${t.id === track.id ? ' selected' : ''}${t.mute ? ' muted-row' : ''}`}>
            <button type="button" className="track-name" onClick={() => selectTrack(t.id)}
              aria-current={t.id === track.id ? 'true' : undefined}
              title={`Select track ${t.id}`}>
              {t.color && <span className="track-dot" style={{ background: t.color }} aria-hidden />}
              <strong>{t.id}</strong> <span>{t.name}</span>
              <small>{t.notes.length} notes</small>
            </button>
            <Knob label="Vol" size="small" value={t.volume} min={0} max={1}
              step={0.01} defaultValue={0.8}
              format={(v) => `${Math.round(v * 100)}%`}
              ariaLabel={`${t.name} volume`}
              onChange={(v) => setTrack(t.id, { volume: v })} />
            <div className="row small">
              <button type="button" className={t.mute ? 'toggle on' : 'toggle'}
                aria-pressed={t.mute} onClick={() => setTrack(t.id, { mute: !t.mute })}>M</button>
              <button type="button" className={t.solo ? 'toggle on solo' : 'toggle'}
                aria-pressed={t.solo} onClick={() => setTrack(t.id, { solo: !t.solo })}>S</button>
            </div>
          </div>
        ))}
      </div>

      <h3>Track {track.id} · {track.name} — notes</h3>
      <div className="row wrap track-actions">
        <form className="row wrap" onSubmit={(e) => { e.preventDefault(); renameTrack(track.id, nameDraft); }}>
          <label className="inline">Rename
            <input value={nameDraft} maxLength={40} onChange={(e) => setNameDraft(e.target.value)}
              aria-label={`New name for track ${track.id}`} />
          </label>
          <button type="submit" className="src-both">Rename track</button>
        </form>
        <label className="inline">Type
          <select value={track.trackType} onChange={(e) => void useStore.getState().command({ type: 'set_track_meta', track: track.id, trackType: e.target.value }, (s) => s)}>
            {['drum', 'keygroup', 'plugin', 'midi', 'cv', 'audio'].map((tp) => <option key={tp} value={tp}>{tp}</option>)}
          </select>
        </label>
        <button type="button" className={`src-dfos toggle${track.midiClock ? ' on' : ''}`}
          onClick={() => void useStore.getState().command({ type: 'set_track_meta', track: track.id, midiClock: !track.midiClock }, (s) => s)}>
          MIDI clock {track.midiClock ? 'on' : 'off'}</button>
        <button type="button" className="src-sampqol" onClick={() => duplicateTrack(track.id)}>Duplicate track</button>
        <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'copy_track_region', track: track.id }, (s) => s)}>Copy region</button>
        <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'paste_track_region', track: track.id }, (s) => s)}>Paste region</button>
        <button type="button" className="src-sampqol" onClick={() => {
          if (!window.confirm(`Explode track ${track.id} (${track.name}) notes into per-pad tracks?`)) return;
          void useStore.getState().command({ type: 'explode_track', track: track.id, confirm: true }, (s) => s);
        }}>Explode track</button>
        <button type="button" className="src-dfos danger" onClick={() => {
          clearTrack(track.id);
        }}>Clear track</button>
      </div>

      <div className="row wrap">
        <label className="inline">Steps
          <select value={steps} onChange={(e) => setSteps(Number(e.target.value))}>
            {[16, 32, 64, 128].map((n) => <option key={n} value={n}>{n} ({n / 16} bars)</option>)}
          </select>
        </label>
        <Knob label="Lane zoom" size="small" value={zoom} min={0.6} max={2.2}
          step={0.1} defaultValue={1} format={(v) => `${v.toFixed(1)}×`}
          ariaLabel="Note lane zoom" onChange={setZoom} />
        <span className="muted">
          Sequence is {bars} bars. Drag a note to move it (step and pad lane),
          or tap a note then tap its destination — handy on touch screens.
        </span>
      </div>

      {pickedNote && (
        <div className="row wrap picked-bar">
          <span>Picked note: pad {pickedNote.pad}, step {pickedNote.step + 1}, {pitchName(pickedNote.pitch)} — tap a lane to drop it.</span>
          <button type="button" onClick={() => { removeNote(track.id, pickedNote.id); setPicked(null); }}>Delete note</button>
          <button type="button" onClick={() => setPicked(null)}>Cancel</button>
        </div>
      )}

      <div className="note-lanes-scroll">
        <div className="note-lanes" style={{ minWidth: `${Math.round(steps * 20 * zoom) + 96}px` }}>
          {[...pads].sort((a,b)=>b.id-a.id).map((pad) => {
            const laneNotes = track.notes.filter((n) => n.pad === pad.id && n.step < steps);
            return (
              <div key={pad.id} className="note-lane-row">
                <span className="lane-label" title={pad.name}>{pad.id} {pad.name}</span>
                <div
                  className="note-lane"
                  role="presentation"
                  aria-label={`Pad ${pad.id} lane, ${laneNotes.length} notes`}
                  style={{
                    backgroundSize: `${100 / steps}% 100%, ${100 / (steps / 16)}% 100%`,
                  }}
                  onDragOver={(e) => { e.preventDefault(); e.dataTransfer.dropEffect = 'move'; }}
                  onDrop={dropOnLane(pad.id)}
                  onClick={clickLane(pad.id)}
                >
                  {laneNotes.map((n: Note) => (
                    <button
                      key={n.id}
                      type="button"
                      draggable
                      className={`note-chip${picked === n.id ? ' picked' : ''}`}
                      style={{
                        left: `${(n.step / steps) * 100}%`,
                        width: `max(14px, ${(n.lengthSteps / steps) * 100}%)`,
                        opacity: 0.45 + n.velocity * 0.55,
                      }}
                      title={`Pad ${n.pad} · step ${n.step + 1} · ${pitchName(n.pitch)} · velocity ${Math.round(n.velocity * 100)}% — drag to move`}
                      aria-label={`Note pad ${n.pad} step ${n.step + 1} ${pitchName(n.pitch)}`}
                      onDragStart={(e) => {
                        dragId.current = n.id;
                        e.dataTransfer.setData('text/plain', n.id);
                        e.dataTransfer.effectAllowed = 'move';
                      }}
                      onDragEnd={() => { dragId.current = null; }}
                      onClick={(e) => { e.stopPropagation(); setPicked(picked === n.id ? null : n.id); }}
                    >
                      {n.step + 1}
                    </button>
                  ))}
                </div>
              </div>
            );
          })}
        </div>
      </div>
      {track.notes.length === 0 && null}
    </section>
  );
}

/* ------------------------------------------------------------------ */
/* F03 Sequence pad view: pads × steps, folding, pencil, zoom         */
/* ------------------------------------------------------------------ */

export function StepEditPanel() {
  const tracks = useStore((s) => s.state.tracks);
  const pads = useStore((s) => s.state.pads);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const selectTrack = useStore((s) => s.selectTrack);
  const selectedPad = useStore((s) => s.selectedPad);
  const selectPad = useStore((s) => s.selectPad);
  const toggleNote = useStore((s) => s.toggleNote);
  const triggerPad = useStore((s) => s.triggerPad);
  const setSequenceBars = useStore((s) => s.setSequenceBars);
  const bars = useStore((s) => s.state.transport.bars);
  const playheadBeat = useStore((s) => s.playheadBeat);
  const playing = useStore((s) => s.state.transport.playing);
  const { steps: seqSteps } = useSequenceSteps();

  const [fold, setFold] = useState(true);
  const [pencil, setPencil] = useState(true);
  const [zoom, setZoom] = useState(1);
  const [steps, setSteps] = useState(64);
  useEffect(() => { setSteps(clamp(seqSteps, 16, 128)); }, [seqSteps]);

  const track = tracks.find((t) => t.id === selectedTrack) ?? tracks[0];
  if (!track) return null;

  const padsWithNotes = new Set(track.notes.map((n) => n.pad));
  const visiblePads = fold && padsWithNotes.size > 0
    ? pads.filter((p) => padsWithNotes.has(p.id))
    : pads;
  const cell = Math.round(22 * zoom);
  const playStep = playing ? Math.floor(playheadBeat * 4) % steps : -1;
  const noteAt = new Map(track.notes.map((n) => [`${n.pad}:${n.step}`, n]));

  return (
    <section className="panel" aria-label="Sequence">
      <div className="panel-head">
        <h2>Sequence</h2>
      </div>

      <div className="row wrap">
        <label className="inline">Track
          <select value={track.id} onChange={(e) => selectTrack(Number(e.target.value))}>
            {tracks.map((t) => <option key={t.id} value={t.id}>{t.id}. {t.name}</option>)}
          </select>
        </label>
        <button type="button" className={pencil ? 'toggle on' : 'toggle'} aria-pressed={pencil}
          onClick={() => setPencil(!pencil)}>
          Pencil {pencil ? 'on — click adds/removes' : 'off — click auditions pad'}
        </button>
        <button type="button" className={fold ? 'toggle on' : 'toggle'} aria-pressed={fold}
          onClick={() => setFold(!fold)}>
          Piano-roll folding {fold ? 'on' : 'off'}
        </button>
        <label className="inline">Sequence bars
          <select value={bars} onChange={(e) => setSequenceBars(Number(e.target.value))}>
            {[1, 2, 4, 8, 16].map((n) => <option key={n} value={n}>{n}</option>)}
          </select>
        </label>
        <label className="inline">Steps shown
          <select value={steps} onChange={(e) => setSteps(Number(e.target.value))}>
            {[16, 32, 64, 128].map((n) => <option key={n} value={n}>{n}</option>)}
          </select>
        </label>
        <Knob label="Zoom" size="small" value={zoom} min={0.6} max={2.4}
          step={0.1} defaultValue={1} format={(v) => `${v.toFixed(1)}×`}
          ariaLabel="Step grid zoom" onChange={setZoom} />
      </div>
      <div className="row wrap">
        <label className="inline">Seq Bank
          <select value={String((useStore.getState().state.wingman0336.sequenceExtra as Record<string, unknown> | undefined)?.bank ?? 'A')}
            onChange={(e) => void useStore.getState().command({ type: 'set_sequence_extra', bank: e.target.value }, (s) => s)}>
            {['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'].map((b) => <option key={b} value={b}>{b}</option>)}
          </select></label>
        <label className="inline">Tempo Mode
          <select value={String((useStore.getState().state.wingman0336.sequenceExtra as Record<string, unknown> | undefined)?.tempoMode ?? 'seq')}
            onChange={(e) => void useStore.getState().command({ type: 'set_sequence_extra', tempoMode: e.target.value }, (s) => s)}>
            <option value="seq">SEQ</option><option value="global">GBL</option>
          </select></label>
        <button type="button" className="src-dfos" onClick={() => void useStore.getState().addSongStep(useStore.getState().state.transport.sequence)}>Quick Add to Song</button>
        <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'capture_sequence_state' }, (s) => s)}>Capture State</button>
        <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'recall_sequence_state' }, (s) => s)}>Recall State</button>
      </div>

      <div className="step-scroll">
        <div
          className="step-grid"
          role="grid"
          aria-label={`Step grid for track ${track.id}`}
          style={{ gridTemplateColumns: `104px repeat(${steps}, ${cell}px)` }}
        >
          <span className="step-corner">Pad ↓ · Step →</span>
          {Array.from({ length: steps }, (_, s) => (
            <span key={`h-${s}`} className={`step-head${s % 16 === 0 ? ' bar' : ''}${s === playStep ? ' playing' : ''}`}>
              {s % 4 === 0 ? s + 1 : ''}
            </span>
          ))}
          {visiblePads.map((pad) => (
            <Fragment key={pad.id}>
              <button
                key={`label-${pad.id}`}
                type="button"
                className={`step-row-label${pad.id === selectedPad ? ' selected' : ''}`}
                onClick={() => selectPad(pad.id)}
                title={`Select pad ${pad.id} ${pad.name} (${pitchName(PAD_PITCH[pad.id - 1])})`}
              >
                {pad.id} {pad.name}
              </button>
              {Array.from({ length: steps }, (_, s) => {
                const n = noteAt.get(`${pad.id}:${s}`);
                return (
                  <button
                    key={`${pad.id}-${s}`}
                    type="button"
                    role="gridcell"
                    aria-pressed={Boolean(n)}
                    aria-label={`Pad ${pad.id} step ${s + 1}${n ? `, note ${pitchName(n.pitch)}` : ', empty'}`}
                    className={[
                      'step-cell',
                      n ? 'on' : '',
                      s % 16 === 0 ? 'bar-start' : s % 4 === 0 ? 'beat-start' : '',
                      s === playStep ? 'playing' : '',
                    ].join(' ')}
                    style={n ? { opacity: 0.45 + n.velocity * 0.55 } : undefined}
                    onClick={() => {
                      selectPad(pad.id);
                      if (pencil) {
                        const added = toggleNote(track.id, pad.id, s);
                        if (added) previewPitch(PAD_PITCH[pad.id - 1], 0.5);
                      } else {
                        triggerPad(pad.id);
                      }
                    }}
                  />
                );
              })}
            </Fragment>
          ))}
        </div>
      </div>
    </section>
  );
}

/* ------------------------------------------------------------------ */
/* F09 Sample page panel                                               */
/* ------------------------------------------------------------------ */

function drawPeaksCanvas(canvas: HTMLCanvasElement | null, peaks: number[], color = '#dce6f5') {
  if (!canvas) return;
  const ctx = canvas.getContext('2d');
  if (!ctx) return;
  const w = canvas.width;
  const h = canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (peaks.length === 0) return;
  ctx.fillStyle = color;
  const mid = h / 2;
  const barW = Math.max(1, w / peaks.length);
  for (let i = 0; i < peaks.length; i++) {
    const v = Math.max(0, Math.min(1, peaks[i]));
    const bh = Math.max(1, v * (h * 0.86));
    ctx.fillRect(i * barW, mid - bh / 2, Math.max(1, barW - 0.5), bh);
  }
}

export function SamplePanel() {
  const state = useStore((s) => s.state);
  const pads = state.pads;
  const selectedPad = useStore((s) => s.selectedPad);
  const selectPad = useStore((s) => s.selectPad);
  const setPadSample = useStore((s) => s.setPadSample);
  const triggerPad = useStore((s) => s.triggerPad);
  const stopAll = useStore((s) => s.stopAll);
  const setPage = useStore((s) => s.setPage);
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);

  const [padBank, setPadBank] = useState<string>(
    state.padBank.letter && /^[A-H]$/.test(state.padBank.letter) ? state.padBank.letter : 'A'
  );
  const [warpBpm, setWarpBpm] = useState<number>(Math.round(state.transport.bpm || 120));
  const [peaksByPath, setPeaksByPath] = useState<Record<string, number[]>>({});
  const [peakErrByPath, setPeakErrByPath] = useState<Record<string, string>>({});
  const [showMarkers, setShowMarkers] = useState<boolean>(true);
  const [warpEditorOpen, setWarpEditorOpen] = useState<boolean>(false);
  const [warpError, setWarpError] = useState<string>('');
  const mainWaveRef = useRef<HTMLCanvasElement | null>(null);

  const activeMt = (state.musicalTracks ?? []).find(
    (m) => m.trackIndex === state.selectedProjectTrackIdx
  ) ?? (state.musicalTracks ?? [])[0] ?? null;
  const bankIdx = Math.max(0, Math.min(7, padBank.charCodeAt(0) - 65));

  const bankPads = Array.from({ length: 16 }, (_, idx) => {
    const padNum = idx + 1;
    const padIdx = bankIdx * 16 + idx;
    if (activeMt) {
      const midiNote = activeMt.noteForPad[padIdx] ?? (36 + padIdx);
      const sName = activeMt.sampleNameForNote[midiNote] ?? '';
      const sFile = activeMt.sampleFileForNote[midiNote] ?? '';
      const vol = activeMt.volumeForPad?.[padIdx] ?? 1.0;
      const legacy = pads[idx];
      return {
        id: padNum,
        padIdx,
        midiNote,
        name: sName,
        path: sFile,
        volume: vol,
        trimStart: legacy?.sample.trimStart ?? 0,
        trimEnd: legacy?.sample.trimEnd ?? 1,
        tuneSemitones: legacy?.sample.tuneSemitones ?? 0,
        normalize: legacy?.sample.normalize ?? false,
        reverse: legacy?.sample.reverse ?? false,
      };
    }
    const legacy = pads[idx];
    return {
      id: padNum,
      padIdx,
      midiNote: 36 + padIdx,
      name: legacy?.sample.name ?? '',
      path: legacy?.sample.path ?? '',
      volume: legacy?.volume ?? 1.0,
      trimStart: legacy?.sample.trimStart ?? 0,
      trimEnd: legacy?.sample.trimEnd ?? 1,
      tuneSemitones: legacy?.sample.tuneSemitones ?? 0,
      normalize: legacy?.sample.normalize ?? false,
      reverse: legacy?.sample.reverse ?? false,
    };
  });

  const pad = bankPads.find((p) => p.id === selectedPad) ?? bankPads[0];
  const hasSample = Boolean(pad.path || pad.name);
  const padNumStr = String(pad.id).padStart(2, '0');
  const sx = (state.wingman0336.sampleExtra && typeof state.wingman0336.sampleExtra === 'object')
    ? state.wingman0336.sampleExtra as Record<string, unknown>
    : {};
  const warpEngine = typeof sx.warpEngine === 'string' ? sx.warpEngine : 'rubberband-r3';
  const warpGrid = typeof sx.warpTargetGrid === 'string' ? sx.warpTargetGrid : '1/16';
  const warpThreshold = typeof sx.warpTransientThreshold === 'number' ? sx.warpTransientThreshold : 0.35;
  const warpMinSpacingMs = typeof sx.warpMinSpacingMs === 'number' ? sx.warpMinSpacingMs : 60;
  const manualMarkers: number[] = Array.isArray(sx.warpMarkers)
    ? sx.warpMarkers.map((n) => Number(n)).filter((n) => Number.isFinite(n) && n >= 0 && n <= 1)
    : [];

  // Bounded-concurrency (max 4) peak fetch/cache for all 16 pads in active bank.
  const bankPathsKey = bankPads.map((p) => p.path).join('|');
  useEffect(() => {
    const todo = Array.from(new Set(bankPads.map((p) => p.path).filter((p) => p && !peaksByPath[p])));
    if (todo.length === 0) return;
    let alive = true;
    let next = 0;
    const worker = async () => {
      while (alive && next < todo.length) {
        const p = todo[next++];
        const isInternal = p.startsWith('content/') || p.startsWith('/data/');
        const reqPath = p.startsWith('/data/') ? p.slice('/data/'.length).replace(/^\/+/, '') : p;
        const rootKind: 'card' | 'internal' = isInternal ? 'internal' : 'card';
        try {
          const res = await probeSampleFile(unitUrl, rootKind, reqPath);
          if (!alive) return;
          const rObj = (res && typeof res === 'object' ? res : {}) as Record<string, unknown>;
          if (rObj.ok === false) {
            const msg = typeof rObj.error === 'string' && rObj.error ? rObj.error : 'sample-info failed';
            setPeakErrByPath((prev) => ({ ...prev, [p]: msg }));
            continue;
          }
          const arr = Array.isArray(rObj.peaks)
            ? (rObj.peaks as unknown[]).map((n) => Number(n) || 0)
            : [];
          if (arr.length > 0) {
            setPeaksByPath((prev) => ({ ...prev, [p]: arr }));
            setPeakErrByPath((prev) => {
              if (!prev[p]) return prev;
              const n = { ...prev };
              delete n[p];
              return n;
            });
          } else {
            const detail = typeof rObj.detail === 'string' && rObj.detail
              ? rObj.detail
              : 'No waveform peaks available for this format on unit.';
            setPeakErrByPath((prev) => ({ ...prev, [p]: detail }));
          }
        } catch (e) {
          if (alive) {
            setPeakErrByPath((prev) => ({
              ...prev,
              [p]: e instanceof Error ? e.message : 'Failed to fetch sample waveform.',
            }));
          }
        }
      }
    };
    const count = Math.min(4, todo.length);
    for (let i = 0; i < count; i++) void worker();
    return () => { alive = false; };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [bankPathsKey, unitUrl]);

  const activePeaks = pad.path ? (peaksByPath[pad.path] ?? []) : [];

  // Compute transient marker positions from peaks using approved defaults
  // (threshold 0.35, min spacing ~60 ms, monotonic snap to target grid).
  const detectedMarkers: { srcFrac: number; dstFrac: number; clamped: boolean }[] = (() => {
    if (activePeaks.length < 4) return [];
    const n = activePeaks.length;
    const gridSteps = warpGrid === '1/4' ? 4 : warpGrid === '1/8' ? 8 : warpGrid === '1/16' ? 16
      : warpGrid === '1/32' ? 32 : warpGrid === '1/8T' ? 12 : 24;
    const minSpacingBins = Math.max(2, Math.round((warpMinSpacingMs / 2000) * n));
    const hits: number[] = [];
    let lastBin = -minSpacingBins;
    for (let i = 1; i < n - 1; i++) {
      const v = activePeaks[i];
      if (v >= warpThreshold && v >= activePeaks[i - 1] && v >= activePeaks[i + 1] && i - lastBin >= minSpacingBins) {
        hits.push(i / (n - 1));
        lastBin = i;
      }
    }
    const merged = Array.from(new Set([...hits, ...manualMarkers])).sort((a, b) => a - b);
    let prevDst = -1;
    let prevSrc = -1;
    return merged.map((srcFrac) => {
      let dstFrac = Math.round(srcFrac * gridSteps) / gridSteps;
      if (prevDst >= 0 && dstFrac <= prevDst) dstFrac = Math.min(1, prevDst + 1 / gridSteps);
      let clamped = false;
      if (prevSrc >= 0) {
        const ds = Math.max(1e-4, srcFrac - prevSrc);
        const dd = Math.max(1e-4, dstFrac - prevDst);
        const ratio = dd / ds;
        if (ratio < 0.5 || ratio > 2.0) {
          clamped = true;
          const cr = Math.max(0.5, Math.min(2.0, ratio));
          dstFrac = Math.min(1, prevDst + ds * cr);
        }
      }
      prevSrc = srcFrac;
      prevDst = dstFrac;
      return { srcFrac, dstFrac, clamped };
    });
  })();

  useEffect(() => {
    const canvas = mainWaveRef.current;
    drawPeaksCanvas(canvas, activePeaks, '#dce6f5');
    if (!canvas || !showMarkers || detectedMarkers.length === 0) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const w = canvas.width;
    const h = canvas.height;
    detectedMarkers.forEach((m) => {
      const sxp = m.srcFrac * w;
      const dxp = m.dstFrac * w;
      ctx.strokeStyle = m.clamped ? '#f59f3d' : '#3cd070';
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(sxp, 18);
      ctx.lineTo(sxp, h);
      ctx.stroke();
      ctx.strokeStyle = 'rgba(245, 197, 66, 0.72)';
      ctx.setLineDash([3, 3]);
      ctx.beginPath();
      ctx.moveTo(dxp, 18);
      ctx.lineTo(dxp, h);
      ctx.stroke();
      ctx.setLineDash([]);
    });
  }, [activePeaks, showMarkers, detectedMarkers]);

  const orderedPads = [13, 14, 15, 16, 9, 10, 11, 12, 5, 6, 7, 8, 1, 2, 3, 4]
    .map((id) => bankPads.find((p) => p.id === id))
    .filter((p): p is NonNullable<typeof p> => Boolean(p));

  const warpEngineId: WarpEngineId = warpEngine === 'signalsmith' ? 'signalsmith' : 'rubberband-r3';
  const formantWarpByPath = (sx.formantWarpByPath && typeof sx.formantWarpByPath === 'object')
    ? sx.formantWarpByPath as Record<string, Partial<FormantWarpSettings>>
    : {};
  const savedWarpForPad = pad.path ? formantWarpByPath[pad.path] : undefined;

  const persistWarpForPad = (next: FormantWarpSettings) => {
    if (!pad.path) return;
    const merged = { ...formantWarpByPath, [pad.path]: next };
    void command({ type: 'set_sample_extra', formantWarpByPath: merged }, (s) => {
      const prevSx = (s.wingman0336.sampleExtra && typeof s.wingman0336.sampleExtra === 'object')
        ? s.wingman0336.sampleExtra as Record<string, unknown>
        : {};
      s.wingman0336 = {
        ...s.wingman0336,
        sampleExtra: { ...prevSx, formantWarpByPath: merged },
      };
      return s;
    });
  };

  const anyClamped = detectedMarkers.some((m) => m.clamped);

  return (
    <section className="panel pad-sample-panel" aria-label="Pad Sample">
      <div className="pad-sample-head">
        <div className="pad-sample-title">
          <h2>Pad Sample</h2>
          <span className="pad-sample-sub">
            {padBank}{padNumStr}{pad.name ? ` · ${pad.name}` : ' · Empty'}
          </span>
        </div>
        <div className="pad-sample-transport">
          <button type="button" className="pad-sample-play" onClick={() => triggerPad(pad.id)}>Play</button>
          <button type="button" className="pad-sample-stop" onClick={() => stopAll()}>Stop</button>
        </div>
      </div>

      {warpError && <p className="muted" role="alert" style={{ color: '#9f1f1f', margin: 0, fontWeight: 700 }}>{warpError}</p>}

      {warpEditorOpen ? (
        <WarpEditorPane
          unitUrl={unitUrl}
          sampleName={pad.name}
          samplePath={pad.path}
          projectBpm={state.transport.bpm || 120}
          engine={warpEngineId}
          initialSettings={savedWarpForPad}
          onPersist={persistWarpForPad}
          onReplaced={(replacedPath, message) => {
            setPeaksByPath((prev) => {
              const next = { ...prev };
              delete next[replacedPath];
              return next;
            });
            note(message);
          }}
          onClose={() => setWarpEditorOpen(false)}
          onNote={note}
        />
      ) : (
        <div className="pad-sample-wave-box" role="img" aria-label={pad.name ? `${pad.name} waveform` : 'Empty sample'}>
          <div className="pad-sample-ruler" aria-hidden="true">
            {[1, 2, 3, 4, 5, 6, 7, 8].map((b) => <span key={b}>{b}</span>)}
          </div>
          <canvas ref={mainWaveRef} width={720} height={118} className="pad-sample-wave-canvas" />
          {pad.path && activePeaks.length === 0 && peakErrByPath[pad.path] && (
            <div className="pad-sample-wave-err" role="alert">{peakErrByPath[pad.path]}</div>
          )}
          <div
            className="pad-sample-trim-shade"
            style={{
              left: `${pad.trimStart * 100}%`,
              width: `${Math.max(1, (pad.trimEnd - pad.trimStart) * 100)}%`,
            }}
          />
          <div className="pad-sample-playhead" style={{ left: `${pad.trimStart * 100}%` }} />
        </div>
      )}

      <div className="pad-sample-ctrl-row">
        <div className="pad-sample-group">
          <span className="pad-sample-group-title">Chop</span>
          <div className="pad-sample-grid-2x2">
            <button type="button" className="pad-sample-btn-green" onClick={() => setPage('chop')}>Regions</button>
            <button type="button" className="pad-sample-btn-blue" onClick={() => setPage('chop')}>Threshold</button>
            <button type="button" className="pad-sample-btn-blue" onClick={() => setPage('chop')}>Manual</button>
            <button type="button" className="pad-sample-btn-blue" onClick={() => setPage('chop')}>Tap</button>
          </div>
        </div>
        <div className="pad-sample-group">
          <span className="pad-sample-group-title">Process</span>
          <div className="pad-sample-grid-2x2">
            <button type="button" className="pad-sample-btn-dark" onClick={() => setPadSample(pad.id, { normalize: !pad.normalize })}>Normalize</button>
            <button type="button" className="pad-sample-btn-dark" onClick={() => setPadSample(pad.id, { reverse: !pad.reverse })}>Reverse</button>
            <button type="button" className="pad-sample-btn-dark" onClick={() => void command({ type: 'start_stem_job', engine: 'ht-demucs', target: 'unit', pad: pad.id }, (s) => s)}>Stems</button>
            <button type="button" className="pad-sample-btn-dark" onClick={() => void command({ type: 'chop_extract', confirm: true }, (s) => s)}>Extract</button>
          </div>
        </div>
        <div className="pad-sample-group">
          <span className="pad-sample-group-title">Warp ({warpEngine === 'signalsmith' ? 'Signalsmith' : 'R3'})</span>
          <div className="pad-sample-warp-row">
            <Knob
              label="BPM"
              sizePx={32}
              tone="panel"
              disabled={!hasSample}
              value={warpBpm}
              min={40}
              max={240}
              step={1}
              defaultValue={Math.round(state.transport.bpm || 120)}
              format={(v) => String(Math.round(v))}
              onChange={(v) => setWarpBpm(Math.round(v))}
            />
            <button
              type="button"
              className={warpEditorOpen ? 'pad-sample-btn-orange' : 'pad-sample-btn-green'}
              disabled={!hasSample && !warpEditorOpen}
              aria-pressed={warpEditorOpen}
              onClick={() => {
                setWarpError('');
                setWarpEditorOpen((v) => !v);
              }}
            >
              Warp
            </button>
            <button
              type="button"
              className="pad-sample-btn-orange"
              disabled={!hasSample}
              onClick={() => {
                void command({ type: 'key_analyze', pad: pad.id }, (s) => s);
                note('Match Key requested.');
              }}
            >
              Match Key
            </button>
          </div>
          <div className="pad-sample-warp-meta">
            <select
              aria-label="Warp target grid"
              value={warpGrid}
              onChange={(e) => void command({ type: 'set_sample_extra', warpTargetGrid: e.target.value }, (s) => s)}
            >
              {['1/4', '1/8', '1/16', '1/32', '1/8T', '1/16T'].map((g) => (
                <option key={g} value={g}>{g}</option>
              ))}
            </select>
            <label style={{ display: 'inline-flex', alignItems: 'center', gap: 3 }}>
              <input type="checkbox" checked={showMarkers} onChange={(e) => setShowMarkers(e.target.checked)} />
              Ticks
            </label>
            {anyClamped && <span style={{ color: '#8f4709' }}>clamped [0.5–2.0×]</span>}
          </div>
        </div>
        <div className="pad-sample-group">
          <span className="pad-sample-group-title">Pitch</span>
          <div className="pad-sample-warp-row">
            <Knob
              label="Semitone"
              sizePx={32}
              tone="panel"
              disabled={!hasSample}
              bipolar
              value={pad.tuneSemitones}
              min={-12}
              max={12}
              step={1}
              defaultValue={0}
              format={(v) => `${v > 0 ? '+' : ''}${Math.round(v)}`}
              onChange={(v) => setPadSample(pad.id, { tuneSemitones: Math.round(v) })}
            />
          </div>
        </div>
      </div>

      <div className="pad-sample-lower">
        <div className="pad-bank-strip" role="group" aria-label="Pad Bank">
          {['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'].map((b) => (
            <button
              key={b}
              type="button"
              className={`pad-bank-btn${padBank === b ? ' active' : ''}`}
              aria-pressed={padBank === b}
              onClick={() => setPadBank(b)}
            >
              {b}
            </button>
          ))}
        </div>
        <div className="pad-mpc-grid" role="group" aria-label="Pads">
          {orderedPads.map((p) => {
            const tilePeaks = p.path ? (peaksByPath[p.path] ?? []) : [];
            const empty = !p.path && !p.name;
            return (
              <div key={`${padBank}-${p.id}`} className="pad-mpc-cell">
                <button
                  type="button"
                  className={`pad-mpc-tile${p.id === pad.id ? ' selected' : ''}${empty ? ' empty' : ''}`}
                  aria-label={`Pad ${padBank}${p.id} ${p.name || 'Empty'}`}
                  onClick={() => {
                    selectPad(p.id);
                    triggerPad(p.id);
                  }}
                >
                  <canvas
                    width={120}
                    height={36}
                    className="pad-mpc-tile-wave"
                    ref={(el) => drawPeaksCanvas(el, tilePeaks, '#f4f7fc')}
                  />
                </button>
                <span className="pad-mpc-tile-label" title={p.name || 'Empty'}>
                  <strong>{padBank}{String(p.id).padStart(2, '0')}</strong>
                  <span>{p.name || '—'}</span>
                </span>
              </div>
            );
          })}
        </div>
      </div>

    </section>
  );
}

/* ------------------------------------------------------------------ */
/* F10 Chop panel                                                      */
/* ------------------------------------------------------------------ */


export interface ChopAssignment { sliceId: string; bank: string; pad: number; occupied: boolean }
/** Melodee-style assignment plan: next empty pads from the first pad,
 *  overflow to next bank, wrap to first bank, then occupied fallback. */
export function chopAssignmentPlan(
  slices: { id: string }[], pads: { id: number; sample: { name: string } }[], firstPad: number,
): ChopAssignment[] {
  const occupiedA = new Set(pads.filter((x) => x.sample.name).map((x) => x.id));
  const cand: { bank: string; pad: number; occupied: boolean }[] = [];
  for (let pad = firstPad; pad <= 16; pad++) if (!occupiedA.has(pad)) cand.push({ bank: 'A', pad, occupied: false });
  for (const bank of ['B', 'C', 'D', 'E', 'F', 'G', 'H']) for (let pad = 1; pad <= 16; pad++) cand.push({ bank, pad, occupied: false });
  for (let pad = 1; pad < firstPad; pad++) if (!occupiedA.has(pad)) cand.push({ bank: 'A', pad, occupied: false });
  for (let pad = firstPad; pad <= 16; pad++) if (occupiedA.has(pad)) cand.push({ bank: 'A', pad, occupied: true });
  for (let pad = 1; pad < firstPad; pad++) if (occupiedA.has(pad)) cand.push({ bank: 'A', pad, occupied: true });
  return slices.map((s, i) => ({ sliceId: s.id, ...(cand[i] ?? { bank: 'H', pad: 16, occupied: true }) }));
}

export function ChopPanel() {
  const chop = useStore((s) => s.state.chop);
  const pads = useStore((s) => s.state.pads);
  const setChop = useStore((s) => s.setChop);
  const detectChop = useStore((s) => s.detectChop);
  const nudgeSlice = useStore((s) => s.nudgeSlice);
  const assignSlice = useStore((s) => s.assignSlice);
  const autoAssignChop = useStore((s) => s.autoAssignChop);
  const selectPad = useStore((s) => s.selectPad);
  const unitUrl = useStore((s) => s.unitUrl);
  const note = useStore((s) => s.note);
  const [detectError, setDetectError] = useState<string | null>(null);
  const runDetect = () => {
    setDetectError(null);
    void detectChop().then((err) => setDetectError(err));
  };
  const [overrides, setOverrides] = useState<Record<string, string>>({});
  const plan = chopAssignmentPlan(chop.slices, pads, chop.autoAssignStartPad).map((a) => {
    const o = overrides[a.sliceId];
    return o ? { ...a, bank: o[0], pad: Number(o.slice(1)),
      occupied: o[0] === 'A' && Boolean(pads.find((x) => x.id === Number(o.slice(1)))?.sample.name) } : a;
  });

  const source = pads.find((p) => p.id === chop.sourcePad);
  const dur = source?.sample.durationSec || 0;
  // 0.3.34 item 28: real slice audition from the fetched sample.
  const auditionSlice = (s: { index: number; start: number; end: number; name: string }) => {
    if (!chop.sourcePath) { note('No chop source loaded — nothing to audition.'); return; }
    if (!dur) { note('Sample fetch failed. Duration unknown, slice cannot be auditioned.'); return; }
    void auditionSample(unitUrl, chop.sourcePath, s.start * dur, s.end * dur)
      .then((err) => { if (err) note(err); });
  };

  return (
    <section className="panel" aria-label="Chop">
      <div className="panel-head">
        <h2>Chop</h2>
        <span className="muted">F10 · {chop.slices.length} slices</span>
      </div>

      <div className="control-grid">
        <span className="row wrap">
          <label>Source pad (sample to chop)
            <select value={chop.sourcePad} onChange={(e) => {
              const id = Number(e.target.value);
              const p = pads.find((x) => x.id === id);
              setChop({ sourcePad: id, sourceName: p?.sample.name ?? '', sourcePath: p?.sample.path ?? '' });
              selectPad(id);
            }}>
              {pads.map((p) => (
                <option key={p.id} value={p.id}>{p.name}{p.sample.name ? ` — ${p.sample.name}` : ''}</option>
              ))}
            </select>
          </label>
          <button type="button" className="primary" onClick={runDetect}>
            Detect slices{chop.sourceName ? ` in ${chop.sourceName}` : ''}
          </button>
          {detectError && (
            <span className="row wrap">
              <span className="muted">{detectError}</span>
              <button type="button" onClick={runDetect}>Retry</button>
            </span>
          )}
        </span>
        <Knob label="Sensitivity" value={chop.sensitivity} min={0} max={1}
          step={0.01} defaultValue={0.6}
          format={(v) => `${Math.round(v * 100)}%`}
          onChange={(v) => setChop({ sensitivity: v })} />
        <Knob label="Minimum slice" value={chop.minSliceMs} min={20} max={1000}
          step={10} defaultValue={120} format={(v) => `${Math.round(v)} ms`}
          onChange={(v) => setChop({ minSliceMs: Math.round(v) })} />
        {source && (
          <>
            <Knob label="Trim start" value={source.sample.trimStart} min={0} max={1} step={0.001}
              defaultValue={0} format={(v) => pct(v) + (dur ? ` · ${sec(v * dur)}` : '')}
              onChange={(v) => useStore.getState().setPadSample(source.id, { trimStart: v })} />
            <Knob label="Trim end" value={source.sample.trimEnd} min={0} max={1} step={0.001}
              defaultValue={1} format={(v) => pct(v) + (dur ? ` · ${sec(v * dur)}` : '')}
              onChange={(v) => useStore.getState().setPadSample(source.id, { trimEnd: v })} />
            <button type="button" className={source.sample.loop ? 'toggle on' : 'toggle'}
              aria-pressed={source.sample.loop}
              onClick={() => useStore.getState().setPadSample(source.id, { loop: !source.sample.loop })}>
              Loop {source.sample.loop ? 'on' : 'off'}
            </button>
          </>
        )}
        <span className="row wrap">
          <button type="button" className="src-sampqol" disabled={chop.slices.length === 0} onClick={() => {
            if (!window.confirm('Auto-assign slices across banks A–H (overwriting occupied pads if planned)?')) return;
            autoAssignChop(plan);
          }}>Auto-assign to pads</button>
          <button type="button" className="src-dfos" disabled={chop.slices.length === 0} onClick={() => {
            if (!window.confirm('Extract chopped slices (overwriting target pad assignments)?')) return;
            void useStore.getState().command({ type: 'chop_extract', confirm: true }, (s) => s);
          }}>Extract slices</button>
          <button type="button" className={`src-dfos toggle${(useStore.getState().state.wingman0336.chop128 as Record<string, unknown> | undefined)?.link ? ' on' : ''}`}
            onClick={() => void useStore.getState().command({ type: 'set_chop_128', link: !((useStore.getState().state.wingman0336.chop128 as Record<string, unknown> | undefined)?.link) }, (s) => s)}>
            Link {(useStore.getState().state.wingman0336.chop128 as Record<string, unknown> | undefined)?.link ? 'on' : 'off'}</button>
          <label>Auto-assign to pad (first pad)
            <select value={chop.autoAssignStartPad}
              onChange={(e) => { setChop({ autoAssignStartPad: Number(e.target.value) }); setOverrides({}); }}>
              {pads.map((p) => <option key={p.id} value={p.id}>Pad {p.id}{p.sample.name ? '' : ' (empty)'}</option>)}
            </select>
          </label>
        </span>
      </div>
      <p className="muted">Playback lights source: real device bank <code>{useStore.getState().state.padBank.letter}</code> ({useStore.getState().state.padBank.source}) · Supports 128 slices across banks A–H.</p>
      {plan.length > 0 && (
        <ol className="chop-assign-preview" aria-label="Auto-assign preview">
          {plan.map((a, i) => (
            <li key={a.sliceId}>
              <span>Slice {i + 1} →</span>
              <select aria-label={`Slice ${i + 1} assignment`} value={`${a.bank}${a.pad}`}
                onChange={(e) => setOverrides((o) => ({ ...o, [a.sliceId]: e.target.value }))}>
                {['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'].map((bank) => (
                  <optgroup key={bank} label={`Bank ${bank}`}>
                    {pads.map((p) => <option key={p.id} value={`${bank}${p.id}`}>{bank}{p.id}</option>)}
                  </optgroup>))}
              </select>
              {a.occupied && <span className="badge warn-badge">occupied — will overwrite</span>}
            </li>))}
        </ol>
      )}

      {chop.slices.length > 0 && (
        <div className="slice-strip" role="group" aria-label="Slice map">
          {chop.slices.map((s) => (
            <button key={s.id} type="button" className="slice-seg"
              style={{ left: `${s.start * 100}%`, width: `${Math.max(1.5, (s.end - s.start) * 100)}%` }}
              title={`${s.name}: ${pct(s.start)}–${pct(s.end)}${s.assignedPad ? ` → pad ${s.assignedPad}` : ''}`}
              onClick={() => auditionSlice(s)}>
              {s.index}
            </button>
          ))}
        </div>
      )}

      {chop.slices.length === 0
        ? null
        : (
          <ol className="slice-list">
            {chop.slices.map((s) => (
              <li key={s.id} className="slice-row">
                <span className="slice-meta">
                  <strong>{s.name}</strong>
                  <small>
                    {pct(s.start)}–{pct(s.end)}
                    {dur ? ` · ${sec(s.start * dur)}–${sec(s.end * dur)}` : ''}
                    {s.assignedPad ? ` · pad ${s.assignedPad}` : ' · unassigned'}
                  </small>
                </span>
                <span className="row wrap small">
                  <button type="button"
                    onClick={() => auditionSlice(s)}
                    aria-label={`Audition ${s.name}`}>
                    ▶ Audition
                  </button>
                  <span className="nudge" role="group" aria-label={`Nudge ${s.name} start`}>
                    {[-10, -1, 1, 10].map((d) => (
                      <button key={d} type="button" onClick={() => nudgeSlice(s.id, d)}
                        aria-label={`Nudge ${s.name} start ${d > 0 ? '+' : ''}${d} milliseconds`}>
                        {d > 0 ? `+${d}` : d}ms
                      </button>
                    ))}
                  </span>
                  <label className="inline">Pad
                    <select value={s.assignedPad ?? ''}
                      aria-label={`Assign ${s.name} to pad`}
                      onChange={(e) => assignSlice(s.id, e.target.value ? Number(e.target.value) : null)}>
                      <option value="">—</option>
                      {pads.map((p) => <option key={p.id} value={p.id}>{p.id}</option>)}
                    </select>
                  </label>
                </span>
              </li>
            ))}
          </ol>
        )}
    </section>
  );
}

/* ------------------------------------------------------------------ */
/* F13 Tuner / key panel                                               */
/* ------------------------------------------------------------------ */

const MAJOR_PROFILE = [6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88];
const MINOR_PROFILE = [6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17];

function estimateKey(notes: Note[]): { key: string; scale: string; confidence: number } | null {
  if (notes.length === 0) return null;
  const hist = new Array(12).fill(0) as number[];
  for (const n of notes) hist[((n.pitch % 12) + 12) % 12] += n.velocity * n.lengthSteps;
  const total = hist.reduce((a, b) => a + b, 0) || 1;
  let best = { score: -Infinity, root: 0, minor: false };
  let second = -Infinity;
  for (let root = 0; root < 12; root++) {
    for (const [profile, minor] of [[MAJOR_PROFILE, false], [MINOR_PROFILE, true]] as const) {
      let score = 0;
      for (let pc = 0; pc < 12; pc++) score += (hist[pc] / total) * profile[(pc - root + 12) % 12];
      if (score > best.score) { second = best.score; best = { score, root, minor }; }
      else if (score > second) second = score;
    }
  }
  const confidence = clamp(0.45 + (best.score - second) * 1.6, 0.3, 0.95);
  return {
    key: `${NOTE_NAMES[best.root]} ${best.minor ? 'minor' : 'major'}`,
    scale: best.minor ? 'natural minor' : 'major (Ionian)',
    confidence,
  };
}

function autoCorrelate(buf: Float32Array, sampleRate: number): number {
  let rms = 0;
  for (let i = 0; i < buf.length; i++) rms += buf[i] * buf[i];
  if (Math.sqrt(rms / buf.length) < 0.01) return -1;
  let r1 = 0; let r2 = buf.length - 1;
  const threshold = 0.2;
  for (let i = 0; i < buf.length / 2; i++) if (Math.abs(buf[i]) < threshold) { r1 = i; break; }
  for (let i = 1; i < buf.length / 2; i++) if (Math.abs(buf[buf.length - i]) < threshold) { r2 = buf.length - i; break; }
  const trimmed = buf.slice(r1, r2);
  const correlations = new Float32Array(trimmed.length);
  for (let lag = 0; lag < trimmed.length; lag++) {
    let sum = 0;
    for (let i = 0; i < trimmed.length - lag; i++) sum += trimmed[i] * trimmed[i + lag];
    correlations[lag] = sum;
  }
  let d = 0;
  while (d < correlations.length - 1 && correlations[d] > correlations[d + 1]) d++;
  let maxValue = -1; let maxLag = -1;
  for (let i = d; i < correlations.length; i++) {
    if (correlations[i] > maxValue) { maxValue = correlations[i]; maxLag = i; }
  }
  if (maxLag <= 0) return -1;
  const x1 = correlations[maxLag - 1] ?? 0;
  const x2 = correlations[maxLag];
  const x3 = correlations[maxLag + 1] ?? 0;
  const shift = (x3 - x1) / (2 * (2 * x2 - x1 - x3) || 1);
  return sampleRate / (maxLag + shift);
}

export function TunerPanel() {
  const tuner = useStore((s) => s.state.tuner);
  const setTuner = useStore((s) => s.setTuner);
  const tracks = useStore((s) => s.state.tracks);
  const selectedTrack = useStore((s) => s.selectedTrack);
  const note = useStore((s) => s.note);
  const [micOn, setMicOn] = useState(false);
  const [micError, setMicError] = useState('');
  const [root, setRoot] = useState('A');
  const [modeName, setModeName] = useState<'major' | 'minor'>('minor');
  const micRef = useRef<{ stream: MediaStream; ctx: AudioContext; raf: number } | null>(null);

  const stopMic = () => {
    const mic = micRef.current;
    if (mic) {
      cancelAnimationFrame(mic.raf);
      mic.stream.getTracks().forEach((t) => t.stop());
      void mic.ctx.close();
      micRef.current = null;
    }
    setMicOn(false);
  };
  useEffect(() => stopMic, []);

  const startMic = async () => {
    setMicError('');
    try {
      if (!navigator.mediaDevices?.getUserMedia) throw new Error('Microphone API unavailable in this browser/context.');
      const stream = await navigator.mediaDevices.getUserMedia({ audio: true });
      const ctx = new AudioContext();
      const source = ctx.createMediaStreamSource(stream);
      const analyser = ctx.createAnalyser();
      analyser.fftSize = 2048;
      source.connect(analyser);
      const buf = new Float32Array(analyser.fftSize);
      const tick = () => {
        analyser.getFloatTimeDomainData(buf);
        const freq = autoCorrelate(buf, ctx.sampleRate);
        if (freq > 30 && freq < 4000) {
          const midiFloat = 69 + 12 * Math.log2(freq / 440);
          const midi = Math.round(midiFloat);
          setTuner({
            note: pitchName(midi),
            cents: Math.round((midiFloat - midi) * 100),
            frequencyHz: Math.round(freq * 10) / 10,
            confidence: 0.85,
            source: 'mic',
          });
        }
        if (micRef.current) micRef.current.raf = requestAnimationFrame(tick);
      };
      micRef.current = { stream, ctx, raf: requestAnimationFrame(tick) };
      setMicOn(true);
      note('Tuner microphone on (optional local measurement; nothing is sent to the unit).');
    } catch (e) {
      setMicError(e instanceof Error ? e.message : 'Microphone unavailable.');
    }
  };

  const track = tracks.find((t) => t.id === selectedTrack);
  const sourceLabel = tuner.source === 'mic'
    ? 'Microphone (measured in this browser)'
    : tuner.source === 'unit'
      ? 'Reported by unit'
      : 'Model placeholder — not measured';

  return (
    <section className="panel" aria-label="Tuner and key">
      <div className="panel-head">
        <h2>Tuner / Key</h2>
        <span className="muted">F13</span>
      </div>

      <div className="tuner-readout">
        <span className="tuner-note">{tuner.note}</span>
        <span className="tuner-meta">
          {tuner.frequencyHz ? `${tuner.frequencyHz.toFixed(1)} Hz` : '— Hz'}
          {' · '}{tuner.cents > 0 ? '+' : ''}{Math.round(tuner.cents)} cents
          {' · '}confidence {Math.round(tuner.confidence * 100)}%
        </span>
        <span className={tuner.source === 'model' ? 'badge warn-badge' : 'badge ok'}>{sourceLabel}</span>
      </div>

      <div className="cents-meter" role="img"
        aria-label={`${Math.round(tuner.cents)} cents ${tuner.cents === 0 ? 'in tune' : tuner.cents > 0 ? 'sharp' : 'flat'}`}>
        <span className="cents-centre" />
        <span className="cents-needle" style={{ left: `${50 + clamp(tuner.cents, -50, 50)}%` }} />
        <small className="cents-lo">−50¢ flat</small>
        <small className="cents-hi">+50¢ sharp</small>
      </div>

      <p className="key-readout">
        Key <strong>{tuner.key}</strong>
        <span className="muted"> · scale {tuner.scale} · source: {tuner.source} (model values are placeholders/estimates until the unit or mic measures them)</span>
      </p>

      <div className="row wrap">
        <button type="button" onClick={() => {
          const est = track ? estimateKey(track.notes) : null;
          if (!est) { note(`Track ${selectedTrack} has no notes to estimate a key from.`); return; }
          setTuner({ ...est, source: 'model' });
          note(`Key estimate (model) from track ${selectedTrack} notes: ${est.key}, confidence ${Math.round(est.confidence * 100)}%.`);
        }}>Estimate key from track {selectedTrack} notes (model)</button>
        <button type="button" onClick={() => {
          if (tuner.frequencyHz > 0) previewPitch(Math.round(69 + 12 * Math.log2(tuner.frequencyHz / 440)), 0.5);
        }}>Play reference tone</button>
        {micOn
          ? <button type="button" onClick={stopMic}>Stop microphone</button>
          : <button type="button" onClick={() => void startMic()}>Use microphone (optional)</button>}
      </div>
      {micError && <p className="muted">Microphone not started: {micError} The model placeholder above still shows.</p>}

      <form className="row wrap" onSubmit={(e) => {
        e.preventDefault();
        setTuner({
          key: `${root} ${modeName}`,
          scale: modeName === 'minor' ? 'natural minor' : 'major (Ionian)',
          confidence: 1,
          source: 'model',
        });
      }}>
        <label className="inline">Set key
          <select value={root} onChange={(e) => setRoot(e.target.value)} aria-label="Key root">
            {NOTE_NAMES.map((n) => <option key={n} value={n}>{n}</option>)}
          </select>
          <select value={modeName} onChange={(e) => setModeName(e.target.value as 'major' | 'minor')} aria-label="Key mode">
            <option value="major">major</option>
            <option value="minor">minor</option>
          </select>
        </label>
        <button type="submit">Set key (model)</button>
      </form>
    </section>
  );
}
