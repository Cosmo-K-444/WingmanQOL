import { useEffect, useMemo, useRef, useState } from 'react';
import { COMPANION_VERSION, blackboxActions, blackboxPush, logControlClick, useStore } from '../store';
import {
  copyUnitFile, deleteToTrash, downloadFileBytes, fetchDebugBlackBox, inspectKitOrSxq,
  listFiles, listInternalFiles, listSnapshots, listTrash, mkdirUnit, moveUnitFile,
  probeSampleFile, renameUnitFile, requestSafeServiceRestart, restoreFromTrash,
  restoreSnapshot, scanExpansions, unpackXpn, uploadRawBytes, type UnitFileEntry,
} from '../api';
import { decodeAndEncodeWav } from '../audio';
import { NOTE_NAMES, type SongStep } from '../types';

/* WingmanQOL 0.3.36 consolidated sidebar pages:
 * Song (DFOS Arrange), Pad FX, Sample Select, Sample Record, Seq Record, File, Debug Black Box.
 * Test source colours (temporary until Kramer says):
 *   .src-dfos = yellow, .src-sampqol = purple, .src-both = teal.
 */

const SECTIONS = ['Intro', 'Verse', 'Pre', 'Chorus', 'Hook', 'Bridge',
  'Break', 'Build', 'Drop', 'Solo', 'Outro'] as const;

const recObj = (v: unknown): Record<string, unknown> =>
  (v && typeof v === 'object' && !Array.isArray(v) ? (v as Record<string, unknown>) : {});

function useSongHistory() {
  const past = useRef<SongStep[][]>([]);
  const future = useRef<SongStep[][]>([]);
  const song = useStore((s) => s.state.song);
  const snapshot = () => { past.current.push(structuredClone(song)); future.current = []; };
  return {
    snapshot,
    canUndo: () => past.current.length > 0,
    canRedo: () => future.current.length > 0,
    undo: () => { const prev = past.current.pop(); if (prev) { future.current.push(structuredClone(song)); useStore.getState().setSongFromHistory(prev); } },
    redo: () => { const next = future.current.pop(); if (next) { past.current.push(structuredClone(song)); useStore.getState().setSongFromHistory(next); } },
  };
}

export function SongPanel() {
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const addSongStep = useStore((s) => s.addSongStep);
  const removeSongStep = useStore((s) => s.removeSongStep);
  const moveSongStep = useStore((s) => s.moveSongStep);
  const updateSongStep = useStore((s) => s.updateSongStep);
  const clearSong = useStore((s) => s.clearSong);
  const playSong = useStore((s) => s.playSong);
  const stop = useStore((s) => s.stop);
  const setMutes = useStore((s) => s.setMutes);
  const selectSequence = useStore((s) => s.selectSequence);
  const setPage = useStore((s) => s.setPage);
  const note = useStore((s) => s.note);
  const hist = useSongHistory();
  const [lanes, setLanes] = useState(16);
  const [sectionDraft, setSectionDraft] = useState('');
  const [exportName, setExportName] = useState('Song Sequence');
  const song = state.song;
  const selected = song.find((x) => x.id === state.songSelected) ?? song[0];
  const totalBars = song.reduce((sum, step) => {
    const seq = state.sequences.find((q) => q.id === step.sequence);
    return sum + (seq ? seq.bars * step.repeats : 0);
  }, 0);
  const shownTracks = state.tracks.slice(0, lanes);
  const blocks = useMemo(() => {
    let offset = 0;
    return song.map((step) => {
      const seq = state.sequences.find((q) => q.id === step.sequence);
      const bars = (seq ? seq.bars : 1) * step.repeats;
      const startPct = totalBars > 0 ? (offset / totalBars) * 100 : 0;
      offset += bars;
      const widthPct = totalBars > 0 ? (bars / totalBars) * 100 : 100;
      return { step, startPct, widthPct };
    });
  }, [song, state.sequences, totalBars]);

  const act = (id: string, color: 'dfos' | 'sampqol' | 'both', fn: () => void) => {
    logControlClick(id, color);
    hist.snapshot();
    fn();
  };

  return (
    <section className="panel" aria-label="Song Arrange">
      <div className="panel-head">
        <h2>Song — DFOS Arrange</h2>
        <span className="muted">song {song.length > 0 ? '01' : '--'}–{String(Math.min(song.length, 32)).padStart(2, '0')} · {totalBars} bars · lanes {lanes} · SHIFT+PAD12 override reserved</span>
      </div>
      <div className="song-steps" role="list" aria-label="Song steps">
        {song.map((step, i) => {
          const seq = state.sequences.find((q) => q.id === step.sequence);
          const isSel = selected?.id === step.id;
          return (
            <button key={step.id} type="button" role="listitem"
              className={`song-step src-dfos${isSel ? ' selected' : ''}${state.songCurrent === step.id ? ' playing' : ''}`}
              onClick={() => { logControlClick(`song-step-${step.id}`, 'dfos'); useStore.setState((s) => ({ state: { ...s.state, songSelected: step.id } })); }}
              title={`${seq?.name ?? `Sequence ${step.sequence}`} ×${step.repeats}${step.tempoBpm > 0 ? ` · ${step.tempoBpm} BPM` : ''}${step.mode === 'once' ? ' · once' : ' · loop'}${step.hold ? ' · hold' : ''}`}>
              {i + 1}. {seq?.name ?? `Seq ${step.sequence}`} ×{step.repeats}
            </button>
          );
        })}
        {song.length === 0 && <span className="muted">No steps — Quick Add or Add below.</span>}
      </div>
      <div className="row wrap">
        <button type="button" className="src-dfos"
          onClick={() => act('song-add', 'dfos', () => addSongStep(state.transport.sequence))}>Add</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => { if (selected) act('song-delete', 'dfos', () => removeSongStep(selected.id)); }}>Delete</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => { if (selected) act('song-dup', 'dfos', () => addSongStep(selected.sequence)); }}>Duplicate</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => {
            if (!selected) return;
            const i = song.findIndex((x) => x.id === selected.id);
            if (i > 0) act('song-move-left', 'dfos', () => moveSongStep(selected.id, i - 1));
          }}>Move Left</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => {
            if (!selected) return;
            const i = song.findIndex((x) => x.id === selected.id);
            if (i < song.length - 1) act('song-move-right', 'dfos', () => moveSongStep(selected.id, i + 1));
          }}>Move Right</button>
        <button type="button" className="src-dfos danger" disabled={song.length === 0}
          onClick={() => {
            if (window.confirm('Clear the whole song chain?')) act('song-clear', 'dfos', () => clearSong());
          }}>Clear All</button>
        <button type="button" className="src-both primary" disabled={song.length === 0}
          onClick={() => { logControlClick('song-play', 'both'); playSong(); }}>Play</button>
        <button type="button" className="src-both"
          onClick={() => { logControlClick('song-stop', 'both'); stop(); useStore.setState((s) => ({ state: { ...s.state, songPlaying: false } })); }}>Stop</button>
        <button type="button" className="src-dfos" disabled={!hist.canUndo()}
          onClick={() => { logControlClick('song-undo', 'dfos'); hist.undo(); }}>Undo</button>
        <button type="button" className="src-dfos" disabled={!hist.canRedo()}
          onClick={() => { logControlClick('song-redo', 'dfos'); hist.redo(); }}>Redo</button>
      </div>
      {selected && (
        <div className="row wrap">
          <label className="inline">Sequence
            <select value={selected.sequence}
              onChange={(e) => act('song-step-seq', 'dfos', () => updateSongStep(selected.id, { sequence: Number(e.target.value) }))}>
              {state.sequences.map((q) => <option key={q.id} value={q.id}>{q.id}. {q.name}</option>)}
            </select></label>
          <label className="inline">Repeats
            <input type="number" min={1} max={64} value={selected.repeats}
              onChange={(e) => act('song-step-rep', 'dfos', () => updateSongStep(selected.id, { repeats: Math.max(1, Math.min(64, Number(e.target.value) || 1)) }))} /></label>
          <label className="inline">Tempo
            <input type="number" min={0} max={300} value={selected.tempoBpm}
              onChange={(e) => act('song-step-bpm', 'dfos', () => updateSongStep(selected.id, { tempoBpm: Math.max(0, Math.min(300, Number(e.target.value) || 0)) }))} /></label>
          <label className="inline">Loop
            <select value={selected.mode}
              onChange={(e) => act('song-step-mode', 'dfos', () => updateSongStep(selected.id, { mode: e.target.value === 'once' ? 'once' : 'loop' }))}>
              <option value="loop">Loop</option><option value="once">Once</option>
            </select></label>
          <button type="button" className={`src-dfos toggle${selected.hold ? ' on' : ''}`}
            aria-pressed={selected.hold}
            onClick={() => act('song-step-hold', 'dfos', () => updateSongStep(selected.id, { hold: !selected.hold }))}>
            Hold {selected.hold ? 'on' : 'off'}</button>
          <label className="inline">Section
            <select value={sectionDraft} onChange={(e) => setSectionDraft(e.target.value)}>
              <option value="">—</option>
              {SECTIONS.map((s) => <option key={s} value={s}>{s}</option>)}
            </select></label>
          <button type="button" className="src-dfos" disabled={!sectionDraft}
            onClick={() => {
              logControlClick('song-section-mark', 'dfos');
              void command({ type: 'set_song_arrange', blocks: [...song, { stepId: selected.id, section: sectionDraft }] }, (s) => s);
              note(`Section "${sectionDraft}" saved in sidecar on step ${song.indexOf(selected) + 1}.`);
              setSectionDraft('');
            }}>
            Set section</button>
          <button type="button" className="src-both"
            onClick={() => { logControlClick('song-open-seq', 'both'); selectSequence(selected.sequence); setPage('step-edit'); }}>
            Open step sequence</button>
        </div>
      )}
      <div className="row wrap">
        <label className="inline">Convert song to sequence
          <input value={exportName} onChange={(e) => setExportName(e.target.value)} maxLength={40} /></label>
        <button type="button" className="src-sampqol" disabled={song.length === 0}
          onClick={() => {
            logControlClick('song-flatten-seq', 'sampqol');
            void command({ type: 'flatten_song_to_sequence', name: exportName.trim() || 'Song Export' }, (s) => s);
          }}>Export to Sequence</button>
      </div>
      <div className="arrange-lanes" aria-label="Track lanes">
        <div className="row wrap small">
          <span className="muted">DFOS Arrange lanes:</span>
          {[4, 8, 16].map((n) => (
            <button key={n} type="button" className={`src-dfos toggle${lanes === n ? ' on' : ''}`}
              aria-pressed={lanes === n} onClick={() => { logControlClick(`song-lanes-${n}`, 'dfos'); setLanes(n); }}>{n}</button>
          ))}
        </div>
        {shownTracks.map((t) => (
          <div key={t.id} className="arrange-lane">
            <span className="arrange-lane-name">{t.id}. {t.name}</span>
            <div className="arrange-lane-track">
              {blocks.map((b, i) => (
                <button key={b.step.id} type="button"
                  className={`arrange-block src-dfos${t.mute ? ' silent' : ''}`}
                  style={{ left: `${b.startPct}%`, width: `${b.widthPct}%` }}
                  title={`${t.name}: step ${i + 1} — click to ${t.mute ? 'unmute' : 'silence'} this track`}
                  onClick={() => { logControlClick(`song-lane-mute-${t.id}`, 'dfos'); setMutes({ [t.id]: !t.mute }); }} />
              ))}
            </div>
          </div>
        ))}
      </div>
      <p className="muted">Status: Play/Stop & sequence switch use real MIDI transport; DFOS Arrange & sections persist in <code>.wmqol</code> sidecar & shared model; device <code>SHIFT+PAD12</code> overlay hook unpinned (`song.dfos-overlay`).</p>
    </section>
  );
}

export function PadFxPanel() {
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const setPage = useStore((s) => s.setPage);
  const remoteTap = useStore((s) => s.remoteTap);
  const pf = recObj(state.wingman0336.padFx);
  const stack = Array.isArray(pf.stack) ? pf.stack.map(String) : [];
  const [fxType, setFxType] = useState(typeof pf.knobFxSelected === 'string' ? pf.knobFxSelected : 'Filter');
  const [amount, setAmount] = useState(typeof pf.amount === 'number' ? pf.amount : 0.5);
  const [newSlotFx, setNewSlotFx] = useState('Beat Repeat');

  const sendPf = (id: string, color: 'sampqol' | 'dfos' | 'both', patch: Record<string, unknown>) => {
    logControlClick(id, color);
    void command({ type: 'set_pad_fx', ...patch }, (s) => {
      s.wingman0336 = { ...s.wingman0336, padFx: { ...recObj(s.wingman0336.padFx), ...patch } };
      return s;
    });
  };

  return (
    <section className="panel" aria-label="Pad FX">
      <div className="panel-head"><h2>Pad FX</h2>
        <span className="muted">stack up to 4 · latch · Fixed fader · Flex Beat · Color Comp · Knob FX · F43 rejected</span></div>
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
          onClick={() => sendPf('padfx-stack-add', 'sampqol', { stack: [...stack, newSlotFx] })}>Stack +</button>
        <button type="button" className={`src-sampqol toggle${pf.latch ? ' on' : ''}`} aria-pressed={Boolean(pf.latch)}
          onClick={() => sendPf('padfx-latch', 'sampqol', { latch: !pf.latch })}>Latch {pf.latch ? 'on' : 'off'}</button>
        <button type="button" className={`src-sampqol toggle${pf.fixedFader ? ' on' : ''}`} aria-pressed={Boolean(pf.fixedFader)}
          onClick={() => sendPf('padfx-fixed-fader', 'sampqol', { fixedFader: !pf.fixedFader })}>Fixed fader {pf.fixedFader ? 'on' : 'off'}</button>
        <button type="button" className={`src-dfos toggle${pf.flexBeat ? ' on' : ''}`} aria-pressed={Boolean(pf.flexBeat)}
          onClick={() => sendPf('padfx-flex-beat', 'dfos', { flexBeat: !pf.flexBeat })}>Flex Beat {pf.flexBeat ? 'on' : 'off'}</button>
      </div>
      {stack.length > 0 && (
        <ul className="file-list">
          {stack.map((fx, i) => (
            <li key={`${fx}-${i}`} className="row wrap">
              <span>Slot {i + 1}: <strong>{fx}</strong></span>
              <button type="button" className="src-sampqol" onClick={() => {
                const next = stack.filter((_, j) => j !== i);
                sendPf(`padfx-slot-rm-${i}`, 'sampqol', { stack: next });
              }}>Remove slot</button>
            </li>
          ))}
        </ul>
      )}
      <div className="row wrap">
        <label className="inline">Knob FX
          <input value={fxType} onChange={(e) => setFxType(e.target.value)} placeholder="fx name" /></label>
        <label className="inline">Amount
          <input type="number" min={0} max={1} step={0.01} value={amount}
            onChange={(e) => setAmount(Math.max(0, Math.min(1, Number(e.target.value) || 0)))} /></label>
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
      <p className="muted">Status: PAD FX / KNOB FX panel buttons use real surface triggers; stack, latch, Fixed, Flex Beat, Color Comp, hide states, and print requests save in shared model & <code>.wmqol</code> sidecar (unit engine hook <code>padfx.engine-control</code> unpinned). F43 macros/XY/snapshots/mastering rejected.</p>
    </section>
  );
}

export function SampleSelectPanel() {
  const unitUrl = useStore((s) => s.unitUrl);
  const state = useStore((s) => s.state);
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
        <button type="button" className="src-sampqol"
          onClick={() => { logControlClick('seqrec-save-project', 'sampqol'); void command({ type: 'save_project' }, (s) => s); }}>
          Save Project (auto snapshot + sidecar)</button>
      </div>
      <p className="muted">Status: Holding SHIFT reveals SHIFT+B1 status in Companion header; Overdub rule (default off, empty pass = no new track, copied name+num, Tracks-full B1/B2/B3 without overwrite) runs in shared model & sidecar (`seq-record.overdub-overlay` unit hook unpinned).</p>
    </section>
  );
}

export function FilePanel() {
  const unitUrl = useStore((s) => s.unitUrl);
  const state = useStore((s) => s.state);
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const [tab, setTab] = useState<'card' | 'internal'>('card');
  const [path, setPath] = useState('');
  const [entries, setEntries] = useState<UnitFileEntry[]>([]);
  const [trash, setTrash] = useState<Record<string, unknown>[]>([]);
  const [snapshots, setSnapshots] = useState<Record<string, unknown>[]>([]);
  const [error, setError] = useState('');
  const [filter, setFilter] = useState('');
  const [sort, setSort] = useState<'name' | 'size'>('name');
  const [hideAutorun, setHideAutorun] = useState(true);
  const [newFolderName, setNewFolderName] = useState('');

  const refresh = async (p: string, which: 'card' | 'internal') => {
    setPath(p); setError('');
    try {
      setEntries(which === 'card' ? await listFiles(unitUrl, p) : await listInternalFiles(unitUrl, p));
      const tr = await listTrash(unitUrl).catch(() => ({ items: [] }));
      setTrash(Array.isArray(tr.items) ? (tr.items as Record<string, unknown>[]) : []);
      const sn = await listSnapshots(unitUrl).catch(() => ({ snapshots: [] }));
      setSnapshots(Array.isArray(sn.snapshots) ? (sn.snapshots as Record<string, unknown>[]) : []);
    } catch (e) { setEntries([]); setError(e instanceof Error ? e.message : 'list failed'); }
  };
  useEffect(() => { void refresh('', tab); }, [unitUrl, tab]);

  const shown = entries
    .filter((e) => (!hideAutorun || (!e.name.startsWith('.') && e.name !== 'autorun' && e.name !== 'autorun.sh' && e.name !== 'System')))
    .filter((e) => e.name.toLowerCase().includes(filter.toLowerCase()))
    .sort((a, b) => sort === 'name' ? a.name.localeCompare(b.name) : b.size - a.size);
  const downloadBase = tab === 'card'
    ? `${unitUrl.replace(/\/+$/, '')}/api/files/download`
    : `${unitUrl.replace(/\/+$/, '')}/api/files/internal/download`;

  return (
    <section className="panel" aria-label="File">
      <div className="panel-head"><h2>File — unit files</h2>
        <span className="muted">{path || (tab === 'card' ? 'Card root' : '/data allow-list')} · {shown.length} shown · Trash ({trash.length}) · Snapshots ({snapshots.length})</span></div>
      <div className="row wrap">
        <button type="button" className={`src-sampqol toggle${tab === 'card' ? ' on' : ''}`} onClick={() => setTab('card')}>Card</button>
        <button type="button" className={`src-sampqol toggle${tab === 'internal' ? ' on' : ''}`} onClick={() => setTab('internal')}>Internal</button>
        <button type="button" className="src-dfos" disabled={!path}
          onClick={() => { const parts = path.split('/').filter(Boolean); parts.pop(); void refresh(parts.join('/'), tab); }}>Up</button>
        <input value={filter} onChange={(e) => setFilter(e.target.value)} placeholder="search / filter" aria-label="Filter files" />
        <label className="inline">Sort
          <select value={sort} onChange={(e) => setSort(e.target.value as 'name' | 'size')}>
            <option value="name">Name</option><option value="size">Size</option>
          </select></label>
        <button type="button" className={`src-dfos toggle${hideAutorun ? ' on' : ''}`}
          onClick={() => setHideAutorun(!hideAutorun)}>Hide autorun/sys {hideAutorun ? 'on' : 'off'}</button>
        <button type="button" className="src-sampqol"
          onClick={() => { logControlClick('file-save-project', 'sampqol'); void command({ type: 'save_project' }, (s) => s); }}>
          Save Project (stock + sidecar)</button>
      </div>
      <div className="row wrap">
        <input value={newFolderName} onChange={(e) => setNewFolderName(e.target.value)} placeholder="New folder name" />
        <button type="button" className="src-dfos" disabled={!newFolderName.trim()} onClick={() => {
          const full = path ? `${path}/${newFolderName.trim()}` : newFolderName.trim();
          logControlClick('file-mkdir', 'dfos');
          void mkdirUnit(unitUrl, tab, full).then(() => { setNewFolderName(''); void refresh(path, tab); })
            .catch((e) => setError(e instanceof Error ? e.message : 'mkdir failed'));
        }}>New Folder</button>
      </div>
      {error && <p className="muted">{error}</p>}
      <ul className="file-list">
        {shown.filter((e) => e.directory).map((e) => {
          const full = path ? `${path}/${e.name}` : e.name;
          return (
            <li key={e.name} className="row wrap">
              <button type="button" className="src-sampqol" onClick={() => void refresh(full, tab)}>{e.name}/</button>
              <button type="button" className="src-dfos danger" onClick={() => {
                if (!window.confirm(`Move folder "${full}" to Trash (non-permanent; can restore)? Loaded project & system paths refused.`)) return;
                logControlClick('file-trash-dir', 'dfos');
                void deleteToTrash(unitUrl, tab, full).then((r) => {
                  note(`Moved to Trash: ${String(r.originalPath)} (${String(r.itemCount)} items, ${String(r.size)} bytes -> ${String(r.trashPath)}).`);
                  void refresh(path, tab);
                }).catch((err) => setError(err instanceof Error ? err.message : 'delete refused'));
              }}>Trash</button>
            </li>
          );
        })}
        {shown.filter((e) => !e.directory).map((e) => {
          const full = path ? `${path}/${e.name}` : e.name;
          return (
            <li key={e.name} className="row wrap">
              <span>{e.name} <small className="muted">{e.size} bytes</small></span>
              <a href={`${downloadBase}?path=${encodeURIComponent(full)}`} download>Download</a>
              <button type="button" className="src-dfos" onClick={() => {
                const next = window.prompt(`Rename ${e.name} to:`, e.name);
                if (!next || next === e.name) return;
                logControlClick('file-rename', 'dfos');
                void renameUnitFile(unitUrl, tab, full, next).then(() => void refresh(path, tab))
                  .catch((err) => setError(err instanceof Error ? err.message : 'rename failed'));
              }}>Rename</button>
              <button type="button" className="src-dfos" onClick={() => {
                const dst = window.prompt(`Copy "${full}" to relative path:`, `${full}.copy`);
                if (!dst) return;
                logControlClick('file-copy', 'dfos');
                void copyUnitFile(unitUrl, tab, full, dst, false).then(() => void refresh(path, tab))
                  .catch((err) => setError(err instanceof Error ? err.message : 'copy failed'));
              }}>Copy</button>
              <button type="button" className="src-dfos" onClick={() => {
                const dst = window.prompt(`Move "${full}" to relative path (confirm overwrite):`, full);
                if (!dst || dst === full) return;
                if (!window.confirm(`Confirm move "${full}" -> "${dst}"?`)) return;
                logControlClick('file-move', 'dfos');
                void moveUnitFile(unitUrl, tab, full, dst, true).then(() => void refresh(path, tab))
                  .catch((err) => setError(err instanceof Error ? err.message : 'move failed'));
              }}>Move</button>
              <button type="button" className="src-dfos danger" onClick={() => {
                if (!window.confirm(`Move "${full}" (${e.size} bytes) to DFOS Trash (restorable)?`)) return;
                logControlClick('file-trash', 'dfos');
                void deleteToTrash(unitUrl, tab, full).then((r) => {
                  note(`Moved to Trash: ${String(r.originalPath)} (${String(r.size)} bytes -> ${String(r.trashPath)}).`);
                  void refresh(path, tab);
                }).catch((err) => setError(err instanceof Error ? err.message : 'delete refused'));
              }}>Trash</button>
            </li>
          );
        })}
      </ul>
      {trash.length > 0 && (
        <div className="callout">
          <strong>DFOS Trash ({trash.length}) — restore anytime:</strong>
          <ul className="file-list">
            {trash.map((t) => (
              <li key={String(t.id)} className="row wrap">
                <span><code>{String(t.originalPath)}</code> · {String(t.itemCount)} items · {String(t.size)} bytes</span>
                <button type="button" className="src-dfos" onClick={() => {
                  if (!window.confirm(`Restore "${String(t.originalPath)}" from Trash?`)) return;
                  logControlClick('file-trash-restore', 'dfos');
                  void restoreFromTrash(unitUrl, String(t.id), false).then(() => void refresh(path, tab))
                    .catch((err) => setError(err instanceof Error ? err.message : 'restore failed'));
                }}>Restore</button>
              </li>
            ))}
          </ul>
        </div>
      )}
      {snapshots.length > 0 && (
        <div className="callout">
          <strong>Snapshots ({snapshots.length}):</strong>
          <ul className="file-list">
            {snapshots.slice(0, 8).map((s) => (
              <li key={String(s.name)} className="row wrap">
                <code>{String(s.name)}</code>
                <button type="button" className="src-sampqol" onClick={() => {
                  if (!window.confirm(`Restore snapshot "${String(s.name)}" into WingmanQOL/restored?`)) return;
                  logControlClick('file-snapshot-restore', 'sampqol');
                  void restoreSnapshot(unitUrl, String(s.name)).then((r) => note(`Restored snapshot to ${String(r.restoredPath)}`))
                    .catch((err) => setError(err instanceof Error ? err.message : 'snapshot restore failed'));
                }}>Restore snapshot</button>
              </li>
            ))}
          </ul>
        </div>
      )}
      <p className="muted">Active jobs: {state.jobs.length}. Loaded project protected: <code>{state.loadedProjectPath || 'none'}</code>. Trash is DFOS-style (never permanent).</p>
    </section>
  );
}

export function DebugBlackBoxPanel() {
  const unitUrl = useStore((s) => s.unitUrl);
  const state = useStore((s) => s.state);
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
