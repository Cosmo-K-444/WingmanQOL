import { Fragment, useEffect, useRef, useState } from 'react';
import { useStore } from '../store';
import { auditionSample, previewPitch } from '../audio';
import { NOTE_NAMES, PAD_PITCH, pitchName, type Note } from '../types';
import Knob from './Knob';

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
  if (!result) return null;
  const kind = result.ok ? 'ok' : 'error';
  const headline = result.ok ? `Sent: ${result.command}` : `Failed: ${result.command}`;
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
  const note = useStore((s) => s.note);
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
      {track.notes.length === 0 && (
        <p className="muted">No notes on this track yet — add some in Sequence below.
          <button type="button" className="linkish" onClick={() => note('Use the Sequence pencil to add notes.')}>How?</button>
        </p>
      )}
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
        <span className="muted">F03 · 16 pads × steps · track {track.id} {track.name}</span>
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
      <p className="muted">
        {fold
          ? padsWithNotes.size > 0
            ? `Folding on: showing only the ${visiblePads.length} pad row${visiblePads.length === 1 ? '' : 's'} with notes on this track. Turn folding off for all 16 pads.`
            : 'Folding on, but this track has no notes yet — showing all 16 pads so you can add some.'
          : 'Folding off: all 16 pad rows shown.'}
        {' '}New notes preview with a browser tone (placeholder, not sample audio).
      </p>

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

export function SamplePanel() {
  const pads = useStore((s) => s.state.pads);
  const selectedPad = useStore((s) => s.selectedPad);
  const selectPad = useStore((s) => s.selectPad);
  const setPadSample = useStore((s) => s.setPadSample);
  const setPadVolume = useStore((s) => s.setPadVolume);
  const triggerPad = useStore((s) => s.triggerPad);

  const pad = pads.find((p) => p.id === selectedPad) ?? pads[0];
  if (!pad) return null;
  const smp = pad.sample;
  const dur = smp.durationSec;

  return (
    <section className="panel" aria-label="Sample">
      <div className="panel-head">
        <h2>Sample</h2>
        <span className="muted">F09 · pad {pad.id} {pad.name}</span>
      </div>

      <div className="row wrap">
        <button type="button" onClick={() => selectPad(((pad.id + 14) % 16) + 1)} aria-label="Previous pad">←</button>
        <label className="inline">Pad
          <select value={pad.id} onChange={(e) => selectPad(Number(e.target.value))}>
            {pads.map((p) => <option key={p.id} value={p.id}>{p.id}. {p.name}</option>)}
          </select>
        </label>
        <button type="button" onClick={() => selectPad((pad.id % 16) + 1)} aria-label="Next pad">→</button>
        <button type="button" onClick={() => triggerPad(pad.id)}>
          Audition pad
        </button>
      </div>

      <p className="sample-name">
        {smp.name ? <><strong>{smp.name}</strong> <span className="muted">{smp.path} · {dur ? sec(dur) : 'duration unknown'}</span></>
          : <span className="muted">No sample assigned to this pad in the model yet.</span>}
      </p>

      <div className="trim-bar" role="img"
        aria-label={`Trim region ${pct(smp.trimStart)} to ${pct(smp.trimEnd)} of the sample`}>
        <div className="trim-region" style={{
          left: `${smp.trimStart * 100}%`,
          width: `${Math.max(1, (smp.trimEnd - smp.trimStart) * 100)}%`,
        }} />
      </div>

      <div className="knob-grid">
        <Knob label="Trim start" value={smp.trimStart} min={0} max={1} step={0.001}
          defaultValue={0} format={(v) => pct(v) + (dur ? ` · ${sec(v * dur)}` : '')}
          onChange={(v) => setPadSample(pad.id, { trimStart: v })} />
        <Knob label="Trim end" value={smp.trimEnd} min={0} max={1} step={0.001}
          defaultValue={1} format={(v) => pct(v) + (dur ? ` · ${sec(v * dur)}` : '')}
          onChange={(v) => setPadSample(pad.id, { trimEnd: v })} />
        <Knob label="Gain" value={smp.gainDb} min={-24} max={12} step={0.5}
          bipolar defaultValue={0}
          format={(v) => `${v > 0 ? '+' : ''}${v.toFixed(1)} dB`}
          onChange={(v) => setPadSample(pad.id, { gainDb: v })} />
        <Knob label="Pad volume" value={pad.volume} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          onChange={(v) => setPadVolume(pad.id, v)} />
        <Knob label="Tune" value={smp.tuneSemitones} min={-12} max={12} step={1}
          bipolar defaultValue={0}
          format={(v) => `${v > 0 ? '+' : ''}${v} st`}
          onChange={(v) => setPadSample(pad.id, { tuneSemitones: v })} />
        <Knob label="Fine tune" value={smp.tuneCents} min={-100} max={100} step={1}
          bipolar defaultValue={0}
          format={(v) => `${v > 0 ? '+' : ''}${v}¢`}
          onChange={(v) => setPadSample(pad.id, { tuneCents: v })} />
      </div>

      <div className="row wrap">
        {([['loop', 'Loop'], ['reverse', 'Reverse'], ['normalize', 'Normalize']] as const).map(([key, label]) => (
          <button key={key} type="button" className={`src-both ${smp[key] ? 'toggle on' : 'toggle'}`}
            aria-pressed={smp[key]}
            onClick={() => setPadSample(pad.id, { [key]: !smp[key] })}>
            {label} {smp[key] ? 'on' : 'off'}
          </button>
        ))}
        <button type="button" className="src-sampqol" onClick={() => setPadSample(pad.id, { trimStart: 0, trimEnd: 1 })}>
          Reset trim
        </button>
        <button type="button" className="src-sampqol danger" onClick={() => {
          if (!window.confirm('Apply destructive sample process / trim to disk (takes snapshot first)?')) return;
          void useStore.getState().command({ type: 'start_sample_job', engine: 'wingman-dsp', pad: pad.id, destructive: true, confirm: true }, (s) => s);
        }}>Destructive Process (Wingman DSP)</button>
      </div>
      <div className="callout">
        <strong>Warp &amp; Stems (Decisions 18 Dec 2026)</strong>
        <div className="row wrap">
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_sample_job', engine: 'rubberband-r2', pad: pad.id }, (s) => s)}>Warp Rubber Band R2 (unit default — unbundled)</button>
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_sample_job', engine: 'rubberband-r3', pad: pad.id }, (s) => s)}>Warp Rubber Band R3 (PC/HQ — unbundled)</button>
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_sample_job', engine: 'signalsmith', pad: pad.id }, (s) => s)}>Warp Signalsmith (MIT — unbundled)</button>
        </div>
        <div className="row wrap">
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_stem_job', engine: 'ht-demucs', target: 'unit', pad: pad.id }, (s) => s)}>Unit Stems: HT-Demucs (MIT)</button>
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_stem_job', engine: 'spleeter', target: 'unit', pad: pad.id }, (s) => s)}>Unit Stems: Spleeter (MIT)</button>
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_stem_job', engine: 'scnet', target: 'companion', pad: pad.id }, (s) => s)}>Companion Stems: SCNet (ONNX WebGPU/WASM)</button>
          <button type="button" className="src-sampqol" onClick={() => void useStore.getState().command({ type: 'start_stem_job', engine: 'open-unmix', target: 'companion', pad: pad.id }, (s) => s)}>Companion Stems: Open-Unmix (MIT)</button>
        </div>
        <p className="muted">External Rubber Band (GPLv2/commercial), Signalsmith (MIT), and ONNX stem model weights require separate installation; jobs fail closed with exact missing-engine status (no silent fallback).</p>
      </div>
      <p className="muted">Trim, loop, reverse, normalize, gain and tune edit the companion
        model and are sent as <code>set_sample_trim</code> / <code>set_sample_loop</code> /
        <code>set_sample_gain</code> / <code>set_sample_tune</code> etc.; the banner above
        says whether the unit applied them.{!dur && smp.name
          ? ' Duration is not in state, so trim is shown normalised and frame conversion uses the last known duration.'
          : ''}</p>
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
      <p className="muted">
        Detect sends <code>chop_analyze</code> (sensitivity + minimum slice). Connected,
        it downloads the source sample and sends its audio for measured transient
        detection. A fetch failure says plainly that chop detect did not run and
        offers Retry; previous real slices stay unchanged; no model slices.
        Assign/auto-assign send
        <code>chop_assign</code>; nudging an assigned slice sends <code>nudge_slice</code>.
        Audition plays the real sample audio fetched from the unit.
      </p>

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
        ? <p className="muted">No slices yet — pick a source pad and press Detect slices.</p>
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
