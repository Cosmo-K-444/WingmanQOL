import { useEffect, useMemo, useRef, useState } from 'react';
import { COMPANION_VERSION, blackboxActions, blackboxPush, useStore } from '../store';
import { listFiles, listInternalFiles, type UnitFileEntry } from '../api';
import type { SongStep } from '../types';

/* 0.3.34 sidebar pages: Song (DFOS Arrange view), Pad FX, Sample
 * Select, Sample Record, Seq Record, File. Controls come from the
 * 0.3.34 prompt key-page specifics; where no unit command exists the
 * control is reported as decision-needed in the build report, never
 * hidden. Test source colours: DFOS-based buttons carry .src-dfos
 * (yellow), SampQOL-based .src-sampqol (purple), overlap .src-both
 * (teal) — temporary, removed when Kramer says. */

const SECTIONS = ['Intro', 'Verse', 'Pre', 'Chorus', 'Hook', 'Bridge',
  'Break', 'Build', 'Drop', 'Solo', 'Outro'] as const;

/** Local undo/redo for song edits (model-side history; the unit keeps
 * its own stock undo). Best-effort until a unit-side song undo route
 * is pinned. */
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
  const song = state.song;
  const selected = song.find((x) => x.id === state.songSelected) ?? song[0];
  const totalBars = song.reduce((sum, step) => {
    const seq = state.sequences.find((q) => q.id === step.sequence);
    return sum + (seq ? seq.bars * step.repeats : 0);
  }, 0);
  const shownTracks = state.tracks.slice(0, lanes);
  // Arrange blocks: one block per song step per lane, width proportional
  // to the step's bars; silent (muted) tracks draw dashed/hollow.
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

  const act = (fn: () => void) => { hist.snapshot(); fn(); };
  return (
    <section className="panel" aria-label="Song Arrange">
      <div className="panel-head"><h2>Song — DFOS Arrange</h2>
        <span className="muted">song {song.length > 0 ? '01' : '--'}–{String(Math.min(song.length, 32)).padStart(2, '0')} · {totalBars} bars · lanes {lanes}</span></div>
      {/* Steps top */}
      <div className="song-steps" role="list" aria-label="Song steps">
        {song.map((step, i) => {
          const seq = state.sequences.find((q) => q.id === step.sequence);
          const isSel = selected?.id === step.id;
          return (
            <button key={step.id} type="button" role="listitem"
              className={`song-step${isSel ? ' selected' : ''}${state.songCurrent === step.id ? ' playing' : ''}`}
              onClick={() => useStore.setState((s) => ({ state: { ...s.state, songSelected: step.id } }))}
              title={`${seq?.name ?? `Sequence ${step.sequence}`} ×${step.repeats}${step.tempoBpm > 0 ? ` · ${step.tempoBpm} BPM` : ''}${step.mode === 'once' ? ' · once' : ' · loop'}${step.hold ? ' · hold' : ''}`}>
              {i + 1}. {seq?.name ?? `Seq ${step.sequence}`} ×{step.repeats}
            </button>
          );
        })}
        {song.length === 0 && <span className="muted">No steps — Quick Add or Add below.</span>}
      </div>
      {/* DFOS-named button row (yellow = DFOS-based) */}
      <div className="row wrap">
        <button type="button" className="src-dfos"
          onClick={() => act(() => addSongStep(state.transport.sequence))}>Add</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => { if (selected) act(() => removeSongStep(selected.id)); }}>Delete</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => { if (selected) act(() => addSongStep(selected.sequence)); }}>Duplicate</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => {
            if (!selected) return;
            const i = song.findIndex((x) => x.id === selected.id);
            if (i > 0) act(() => moveSongStep(selected.id, i - 1));
          }}>Move Left</button>
        <button type="button" className="src-dfos" disabled={!selected}
          onClick={() => {
            if (!selected) return;
            const i = song.findIndex((x) => x.id === selected.id);
            if (i < song.length - 1) act(() => moveSongStep(selected.id, i + 1));
          }}>Move Right</button>
        <button type="button" className="src-dfos" disabled={song.length === 0}
          onClick={() => {
            if (window.confirm('Clear the whole song chain?')) act(() => clearSong());
          }}>Clear All</button>
        <button type="button" className="src-dfos primary" disabled={song.length === 0}
          onClick={playSong}>Play</button>
        <button type="button" className="src-dfos"
          onClick={() => { stop(); useStore.setState((s) => ({ state: { ...s.state, songPlaying: false } })); }}>Stop</button>
        <button type="button" className="src-dfos" disabled={!hist.canUndo()}
          onClick={hist.undo}>Undo</button>
        <button type="button" className="src-dfos" disabled={!hist.canRedo()}
          onClick={hist.redo}>Redo</button>
      </div>
      {/* Selected step controls */}
      {selected && (
        <div className="row wrap">
          <label className="inline">Sequence
            <select value={selected.sequence}
              onChange={(e) => act(() => updateSongStep(selected.id, { sequence: Number(e.target.value) }))}>
              {state.sequences.map((q) => <option key={q.id} value={q.id}>{q.id}. {q.name}</option>)}
            </select></label>
          <label className="inline">Repeats
            <input type="number" min={1} max={64} value={selected.repeats}
              onChange={(e) => act(() => updateSongStep(selected.id, { repeats: Math.max(1, Math.min(64, Number(e.target.value) || 1)) }))} /></label>
          <label className="inline">Tempo
            <input type="number" min={0} max={300} value={selected.tempoBpm}
              onChange={(e) => act(() => updateSongStep(selected.id, { tempoBpm: Math.max(0, Math.min(300, Number(e.target.value) || 0)) }))} /></label>
          <label className="inline">Loop
            <select value={selected.mode}
              onChange={(e) => act(() => updateSongStep(selected.id, { mode: e.target.value === 'once' ? 'once' : 'loop' }))}>
              <option value="loop">Loop</option><option value="once">Once</option>
            </select></label>
          <button type="button" className={selected.hold ? 'toggle on' : 'toggle'}
            aria-pressed={selected.hold}
            onClick={() => act(() => updateSongStep(selected.id, { hold: !selected.hold }))}>
            Hold {selected.hold ? 'on' : 'off'}</button>
          <label className="inline">Section
            <select value={''} onChange={(e) => { setSectionDraft(e.target.value); }}>
              <option value="">—</option>
              {SECTIONS.map((s) => <option key={s} value={s}>{s}</option>)}
            </select></label>
          <button type="button" disabled={!sectionDraft}
            onClick={() => { note(`Section "${sectionDraft}" marked on step ${song.indexOf(selected) + 1} (companion label only — unit-side section names need a decision).`); setSectionDraft(''); }}>
            Set section</button>
          <button type="button"
            onClick={() => { selectSequence(selected.sequence); setPage('step-edit'); }}>
            Open step sequence</button>
        </div>
      )}
      <p className="muted">Decision needed: build into one sequence, record
        into steps while playing, delete track part, silent-same-sequence
        all steps — no unit command exists for these DFOS extras yet.</p>
      {/* 16 track lanes, left-to-right time */}
      <div className="arrange-lanes" aria-label="Track lanes">
        <div className="row wrap small">
          <span className="muted">Lanes shown:</span>
          {[4, 8, 16].map((n) => (
            <button key={n} type="button" className={lanes === n ? 'toggle on' : 'toggle'}
              aria-pressed={lanes === n} onClick={() => setLanes(n)}>{n}</button>
          ))}
        </div>
        {shownTracks.map((t) => (
          <div key={t.id} className="arrange-lane">
            <span className="arrange-lane-name">{t.id}. {t.name}</span>
            <div className="arrange-lane-track">
              {blocks.map((b, i) => (
                <button key={b.step.id} type="button"
                  className={`arrange-block${t.mute ? ' silent' : ''}`}
                  style={{ left: `${b.startPct}%`, width: `${b.widthPct}%` }}
                  title={`${t.name}: ${b.step.sequence ? `sequence step ${i + 1}` : ''} — click to ${t.mute ? 'unmute' : 'silence'} this track`}
                  onClick={() => setMutes({ [t.id]: !t.mute })} />
              ))}
            </div>
          </div>
        ))}
      </div>
    </section>
  );
}

/** Pad FX mirror (prompt key-page spec 5). Only set_knob_fx has a unit
 * command; the rest of the PAD FX surface is decision-needed and listed
 * plainly, never hidden. */
export function PadFxPanel() {
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const [fxType, setFxType] = useState('');
  const [amount, setAmount] = useState(0);
  return (
    <section className="panel" aria-label="Pad FX">
      <div className="panel-head"><h2>Pad FX — mirror PAD FX</h2>
        <span className="muted">amount · latch · stack 4 · Flex Beat · inserts · Knob FX</span></div>
      <div className="row wrap">
        <label className="inline">Knob FX type
          <input value={fxType} onChange={(e) => setFxType(e.target.value)}
            placeholder="fx name" /></label>
        <label className="inline">Amount
          <input type="number" min={0} max={1} step={0.01} value={amount}
            onChange={(e) => setAmount(Math.max(0, Math.min(1, Number(e.target.value) || 0)))} /></label>
        <button type="button" className="src-sampqol" disabled={!fxType.trim()}
          onClick={() => { void command({ type: 'set_knob_fx', fx: fxType.trim(), amount }, (s) => s); note('Knob FX sent to unit.'); }}>
          Set Knob FX</button>
        <button type="button" disabled
          title="Decision needed: no unit command for pad FX print/hold/bypass/hide yet">Print Pad FX</button>
        <button type="button" disabled
          title="Decision needed: no unit command for Flex Beat yet">Flex Beat</button>
      </div>
      <p className="muted">Decision needed (no unit command exists): Flex
        Beat, Color Comp, Knob FX hold/bypass/hide, master slot
        hide/remove, extra inserts, Fixed fader amount, plugin inserts,
        print confirm, sends/returns, recorded FX automation. Not built:
        macros, XY, snapshots, mastering (excluded by prompt).</p>
    </section>
  );
}

/** Sample Select mirror (prompt key-page spec 7). Browse/preview/load
 * wired through /api/files + assign_sample_to_pad; pool/tags/Match Key
 * are decision-needed. */
export function SampleSelectPanel() {
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const [path, setPath] = useState('');
  const [entries, setEntries] = useState<UnitFileEntry[]>([]);
  const [error, setError] = useState('');
  const [targetPad, setTargetPad] = useState(1);
  const [filter, setFilter] = useState('');
  const refresh = async (p: string) => {
    setPath(p); setError('');
    try { setEntries(await listFiles(unitUrl, p)); }
    catch (e) { setEntries([]); setError(e instanceof Error ? e.message : 'list failed'); }
  };
  useEffect(() => { void refresh(''); }, [unitUrl]);
  const shown = entries.filter((e) => !e.name.startsWith('.')
    && e.name.toLowerCase().includes(filter.toLowerCase()));
  return (
    <section className="panel" aria-label="Sample Select">
      <div className="panel-head"><h2>Sample Select — mirror SAMPLE SELECT (no SHIFT)</h2>
        <span className="muted">{path || 'root'} · {shown.length} shown</span></div>
      <div className="row wrap">
        <button type="button" className="src-sampqol" disabled={!path}
          onClick={() => { const parts = path.split('/').filter(Boolean); parts.pop(); void refresh(parts.join('/')); }}>Up</button>
        <input value={filter} onChange={(e) => setFilter(e.target.value)}
          placeholder="search / filter" aria-label="Filter samples" />
        <label className="inline">Target pad
          <select value={targetPad} onChange={(e) => setTargetPad(Number(e.target.value))}>
            {Array.from({ length: 16 }, (_, i) => <option key={i + 1} value={i + 1}>{i + 1}</option>)}
          </select></label>
      </div>
      {error && <p className="muted">{error}</p>}
      <ul className="file-list">
        {shown.filter((e) => e.directory).map((e) => (
          <li key={e.name}><button type="button"
            onClick={() => void refresh(path ? `${path}/${e.name}` : e.name)}>{e.name}/</button></li>
        ))}
        {shown.filter((e) => !e.directory).map((e) => (
          <li key={e.name} className="row wrap">
            <span>{e.name}</span>
            <button type="button" className="src-sampqol"
              onClick={() => {
                const full = path ? `${path}/${e.name}` : e.name;
                void command({ type: 'assign_sample_to_pad', pad: targetPad, path: full, confirm: true }, (s) => s);
                note(`Load requested for pad ${targetPad}.`);
              }}>Load to pad {targetPad}</button>
          </li>
        ))}
      </ul>
      <p className="muted">Decision needed (no unit command exists): pool,
        tags, FLAC/MP3/expansions/kits filters, Load Kit, Home, hide
        autorun, remember, warp BPM, semitone adjust, Match Key autowarp,
        sort/recent.</p>
    </section>
  );
}

/** Sample Record mirror (prompt key-page spec 8). Label is "Sample
 * Record", not Arm. No unit record command exists yet: controls are
 * listed for the record, wiring reported as decision-needed. */
export function SampleRecordPanel() {
  const note = useStore((s) => s.note);
  const [source, setSource] = useState('front');
  const [threshold, setThreshold] = useState(-24);
  const [seqBars, setSeqBars] = useState(4);
  const [targetPad, setTargetPad] = useState(1);
  const [inputFx, setInputFx] = useState('');
  const [monitor, setMonitor] = useState(false);
  return (
    <section className="panel" aria-label="Sample Record">
      <div className="panel-head"><h2>Sample Record — mirror SAMPLE RECORD</h2>
        <span className="muted">stock start SAMPLE RECORD arms · PLAY starts</span></div>
      <div className="row wrap">
        <label className="inline">Source
          <select value={source} onChange={(e) => setSource(e.target.value)}>
            <option value="front">Front</option>
            <option value="rear-usb">Rear + USB</option>
          </select></label>
        <label className="inline">Threshold dB
          <input type="number" min={-60} max={0} value={threshold}
            onChange={(e) => setThreshold(Number(e.target.value) || 0)} /></label>
        <label className="inline">Sequence length (bars)
          <input type="number" min={1} max={64} value={seqBars}
            onChange={(e) => setSeqBars(Number(e.target.value) || 1)} /></label>
        <label className="inline">Target pad
          <select value={targetPad} onChange={(e) => setTargetPad(Number(e.target.value))}>
            {Array.from({ length: 16 }, (_, i) => <option key={i + 1} value={i + 1}>{i + 1}</option>)}
          </select></label>
        <label className="inline">Input FX
          <input value={inputFx} onChange={(e) => setInputFx(e.target.value)}
            placeholder="Input FX 3 name" /></label>
        <button type="button" className={monitor ? 'toggle on' : 'toggle'}
          aria-pressed={monitor} onClick={() => setMonitor(!monitor)}>
          Monitor {monitor ? 'on' : 'off'}</button>
        <button type="button" className="src-sampqol"
          onClick={() => note(`Sample Record settings staged: source ${source}, threshold ${threshold} dB, ${seqBars} bars, pad ${targetPad}${inputFx ? `, Input FX ${inputFx}` : ''}. Start recording on the unit (SAMPLE RECORD then PLAY); no unit record command exists yet — decision needed.`)}>
          Stage settings</button>
      </div>
      <p className="muted">Device side stays stock: B3 Stop/To Seq/Flatten/Keep,
        STOP stays page, meter, input monitor/record volume, To Seq,
        looper merged passes, resample one pad FX print, 4-loop looper,
        10-minute audio tracks, skip-back 40 s, looper metronome/count-in.
        Decision needed: unit record/looper commands.</p>
    </section>
  );
}

/** Seq Record mirror (prompt key-page spec 9). Label is "Seq Record". */
export function SeqRecordPanel() {
  const note = useStore((s) => s.note);
  const [overdub, setOverdub] = useState(false);
  return (
    <section className="panel" aria-label="Seq Record">
      <div className="panel-head"><h2>Seq Record — mirror SEQ RECORD</h2>
        <span className="muted">stock arm · Play starts</span></div>
      <div className="row wrap">
        <button type="button" className={overdub ? 'toggle on' : 'toggle'}
          aria-pressed={overdub} onClick={() => setOverdub(!overdub)}>
          Overdub into new track {overdub ? 'on' : 'off'}</button>
        <button type="button" className="src-sampqol"
          onClick={() => note(`Overdub toggle ${overdub ? 'on' : 'off'} (companion-side default off). Device: SHIFT+B1 toggles, holding SHIFT shows it; every noted overdub gets a new empty track, empty pass gets none. No unit command for the toggle route yet — decision needed.`)}>
          Note toggle state</button>
      </div>
      <p className="muted">Device side stays stock: B1 Keep current / B2 Stop /
        B3 New sequence overlay, copied name + number, stock undo,
        sidecar + stock project save with snapshot, recorded pad/track
        mutes, Track Mute stays open, Pad FX automation, per-sequence
        mute recall, click/count-in modes, automation modes, RecQ, Note
        Repeat. Decision needed: unit overdub/record commands.</p>
    </section>
  );
}

/** File page (0.3.35 internal memory spec): real unit file list, Card
 * tab lists the card root (autorun/system hidden by default), Internal
 * tab lists the allowed /data user-area folders only -- never a card
 * folder named Internal, never the /data root contents beyond the
 * allow-list. Exact unavailable/no-user-area messages come from the
 * unit. Rename/delete/move/import/export have no unit command yet --
 * decision-needed, listed plainly. */
export function FilePanel() {
  const unitUrl = useStore((s) => s.unitUrl);
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const [tab, setTab] = useState<'card' | 'internal'>('card');
  const [path, setPath] = useState('');
  const [entries, setEntries] = useState<UnitFileEntry[]>([]);
  const [error, setError] = useState('');
  const [filter, setFilter] = useState('');
  const [sort, setSort] = useState<'name' | 'size'>('name');
  const refresh = async (p: string, which: 'card' | 'internal') => {
    setPath(p); setError('');
    try {
      setEntries(which === 'card' ? await listFiles(unitUrl, p)
                                  : await listInternalFiles(unitUrl, p));
    }
    catch (e) { setEntries([]); setError(e instanceof Error ? e.message : 'list failed'); }
  };
  useEffect(() => { void refresh('', tab); }, [unitUrl, tab]);
  const shown = entries
    .filter((e) => !e.name.startsWith('.') && e.name.toLowerCase().includes(filter.toLowerCase()))
    .sort((a, b) => sort === 'name' ? a.name.localeCompare(b.name) : b.size - a.size);
  const downloadBase = tab === 'card'
    ? `${unitUrl.replace(/\/+$/, '')}/api/files/download`
    : `${unitUrl.replace(/\/+$/, '')}/api/files/internal/download`;
  return (
    <section className="panel" aria-label="File">
      <div className="panel-head"><h2>File — unit files</h2>
        <span className="muted">
          {path || (tab === 'card' ? 'Card root' : '/data')} · {shown.length} shown · system entries hidden</span></div>
      <div className="row wrap">
        <button type="button" className={tab === 'card' ? 'toggle on' : 'toggle'}
          aria-pressed={tab === 'card'} onClick={() => setTab('card')}>Card</button>
        <button type="button" className={tab === 'internal' ? 'toggle on' : 'toggle'}
          aria-pressed={tab === 'internal'} onClick={() => setTab('internal')}>Internal</button>
        <button type="button" disabled={!path}
          onClick={() => { const parts = path.split('/').filter(Boolean); parts.pop(); void refresh(parts.join('/'), tab); }}>Up</button>
        <input value={filter} onChange={(e) => setFilter(e.target.value)}
          placeholder="search / filter" aria-label="Filter files" />
        <label className="inline">Sort
          <select value={sort} onChange={(e) => setSort(e.target.value as 'name' | 'size')}>
            <option value="name">Name</option><option value="size">Size</option>
          </select></label>
        <button type="button" className="src-sampqol"
          onClick={() => { void command({ type: 'save_project' }, (s) => s); note('Save Project requested (stock project + Wingman extra data).'); }}>
          Save Project</button>
      </div>
      {error && <p className="muted">{error}</p>}
      <ul className="file-list">
        {shown.filter((e) => e.directory).map((e) => (
          <li key={e.name}><button type="button"
            onClick={() => void refresh(path ? `${path}/${e.name}` : e.name, tab)}>{e.name}/</button></li>
        ))}
        {shown.filter((e) => !e.directory).map((e) => (
          <li key={e.name} className="row wrap">
            <span>{e.name} <small className="muted">{e.size} bytes</small></span>
            <a href={`${downloadBase}?path=${encodeURIComponent(path ? `${path}/${e.name}` : e.name)}`}
              download>Preview / download</a>
          </li>
        ))}
      </ul>
      <p className="muted">Internal tab: /data allow-list only (unit side);
        TempProjects hidden from the normal list. Decision needed (no unit
        command exists): rename, delete, copy, move, new folder,
        import/export, kit listing, sidecar/snapshot listing, overwrite
        restore. Path guard and hide-system default are on (unit side).</p>
    </section>
  );
}

/** Debug Black Box (0.3.34 prompt): companion-side best effort.
 * Ring buffer + error catcher live in store.ts; this panel shows them
 * plus build fingerprint, service/helper health and a bug-bundle
 * download. Unit-side crash dumps/minidumps need a decision. */
export function DebugBlackBoxPanel() {
  const state = useStore((s) => s.state);
  const helperStatus = useStore((s) => s.helperStatus);
  const [, force] = useState(0);
  const entries = blackboxActions.slice(-50);
  const bundle = () => {
    const body = JSON.stringify({
      companion: COMPANION_VERSION,
      firmware: state.unit.firmware, modVersion: state.unit.modVersion,
      helper: helperStatus,
      actions: blackboxActions,
    }, null, 2);
    const url = URL.createObjectURL(new Blob([body], { type: 'application/json' }));
    const a = document.createElement('a');
    a.href = url; a.download = 'wingman-bug-bundle.json'; a.click();
    URL.revokeObjectURL(url);
  };
  return (
    <section className="panel" aria-label="Debug Black Box">
      <div className="panel-head"><h2>Debug Black Box</h2>
        <span className="muted">companion-side · last {entries.length}/500 actions</span></div>
      <div className="row wrap">
        <button type="button" onClick={() => force((n) => n + 1)}>Refresh</button>
        <button type="button" onClick={bundle}>Download bug bundle</button>
        <button type="button" onClick={() => { blackboxPush({ at: Date.now(), command: 'manual-reload', ok: true }); window.location.reload(); }}>Safe reload</button>
      </div>
      <p className="muted">Build fingerprint: companion {COMPANION_VERSION} ·
        firmware {state.unit.firmware} · mod {state.unit.modVersion}.
        Service/helper health: helper {helperStatus} ·
        present {String(state.routing.helperPresent)}.
        Audio dropout counter, slow action timer, minidump/stack trace,
        crash-dump retention (last 5) and previous crash banner are
        unit-side — decision needed. No passwords/tokens/project audio
        are stored here.</p>
      <ul className="file-list" aria-label="Recent actions">
        {entries.length === 0 && <li className="muted">No actions recorded yet.</li>}
        {[...entries].reverse().map((e, i) => (
          <li key={i} className="row wrap">
            <span className="muted">{new Date(e.at).toLocaleTimeString()}</span>
            <code>{e.command}</code>
            <span className={e.ok ? 'badge ok' : 'badge warn-badge'}>{e.ok ? 'ok' : (e.error ?? 'failed')}</span>
          </li>
        ))}
      </ul>
    </section>
  );
}
