import { useState } from 'react';
import { useStore } from '../store';
import { MCP_TOOLS } from '../types';
import { previewMetronomeSchedule } from '../audio';
import Knob from './Knob';
import { TunerPanel } from './Phase2Panels';
import { DebugBlackBoxPanel } from './Pages';

/* Phase 3 panels: F04 Track View selection/loop/fades, F05 rec
 * quantize/humanize/spread, F17 sequences/song, F18 mutes, F19
 * global metronome, F23 erasing automation, plus Settings with MCP
 * discoverability. Status reports real / model / partial plainly. */

const stepOf = (tick: number) => Math.floor(tick / 24);

interface Phase3StatusItem {
  item: number; title: string; status: string;
}

export function Phase3StatusPanel() {
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const padBank = useStore((s) => s.state.padBank);
  const surface = useStore((s) => s.state.surface);
  const state = useStore((s) => s.state);
  const [items, setItems] = useState<Phase3StatusItem[]>([]);
  // Mirror LED states from surface LEDs, measured identities only.
  const ledEntries = Object.entries(surface.leds)
    .filter(([, v]) => v > 0)
    .map(([cc, v]) => `CC${cc}:${v}`);
  const checkStatus = () => {
    void command({ type: 'phase3_status' }, (s) => s).then((res) => {
      const r = res?.result && typeof res.result === 'object'
        ? res.result as Record<string, unknown> : null;
      if (r && Array.isArray(r.items)) {
        setItems(r.items.map((it) => {
          const o = it as Record<string, unknown>;
          return {
            item: Number(o.item ?? 0), title: String(o.title ?? ''),
            status: String(o.status ?? ''),
          };
        }));
      }
      note('Phase 3 status requested from the unit.');
    });
  };
  return <section className="panel" aria-label="Phase 3 status">
    <div className="panel-head"><h2>Phase 3 items 1–8</h2>
      <span className="muted">real / model / partial status</span></div>
    <p className="muted">Device bank: <strong>{padBank.letter}</strong> · {padBank.source} ·
      {padBank.disconnected ? 'surface stale — last known bank kept until a fresh LED returns' : `watchdog ${padBank.watchdog}`}.
      PAD BANK measured ch1 note 35; pads while held choose A–H.</p>
    <ol className="song-list">{items.map((it) => (
      <li key={it.item} className="song-row">
        <span>{it.item}. {it.title}</span>
        <span className="badge">{it.status}</span>
      </li>))}
      {items.length === 0 && <li className="song-row muted">
        Press Check Phase 3 status for the item list.</li>}
    </ol>
    <div className="row wrap"><button type="button" onClick={checkStatus}>
      Check Phase 3 status</button>
    <button type="button" onClick={() => { void command({ type: 'get_pad_bank' }, (s) => s); note('Device bank requested from stock LED truth.'); }}>
      Check device bank</button></div>
    <div className="callout" aria-label="Follow status">
      <strong>Follow status</strong>
      <ul className="settings-steps">
        <li>Mode: {state.mpcMode} ({state.mpcModeId})</li>
        <li>Time Correct popup: {state.committedPopup === 'time-correct' ? 'showing' : 'none'}</li>
        <li>Sample Save popup: {state.committedPopup === 'sample-save' ? 'showing' : 'none'}</li>
        <li>Project Save pending: {state.committedPopup === 'project-save' ? 'pending' : 'none'}</li>
        <li>Overlay: {state.mpcOverlay} (fail-closed)</li>
        <li>Mirror LEDs (surface): {ledEntries.length ? ledEntries.join(' ') : 'none lit'}</li>
      </ul>
    </div>
  </section>;
}

export function TrackViewPhase3Panel() {
  const view = useStore((s) => s.state.trackView);
  const tracks = useStore((s) => s.state.tracks);
  const bars = useStore((s) => s.state.transport.bars);
  const setTrackSelection = useStore((s) => s.setTrackSelection);
  const applySelectionFades = useStore((s) => s.applySelectionFades);
  const setNoteProbability = useStore((s) => s.setNoteProbability);
  const undoPhase3 = useStore((s) => s.undoPhase3);
  const [probability, setProbability] = useState(1);
  const totalSteps = bars * 16;
  const track = tracks.find((t) => t.id === view.track);
  const selected = track?.notes.filter(
    (n) => n.startTick >= view.startTick && n.startTick < view.endTick) ?? [];
  const mutedSelected = selected.filter((n) => n.probability === 0).length;
  return (
    <section className="panel" aria-label="Track View selection">
      <div className="panel-head"><h2>Track View — selection, loop, fades</h2>
        <span className="muted">F04 · track {view.track} {track?.name ?? ''} · {selected.length} notes selected{mutedSelected > 0 ? ` · ${mutedSelected} probability-zero muted` : ''}</span></div>
      <div className="knob-grid">
        <Knob label="Selection start" size="small" value={stepOf(view.startTick)}
          min={0} max={totalSteps - 1} step={1} defaultValue={0}
          format={(v) => `step ${Math.round(v) + 1}`}
          onChange={(v) => setTrackSelection({
            startTick: Math.round(v) * 24,
            endTick: Math.max(view.endTick, (Math.round(v) + 1) * 24),
          })} />
        <Knob label="Selection end" size="small" value={stepOf(view.endTick)}
          min={1} max={totalSteps} step={1} defaultValue={16}
          format={(v) => `step ${Math.round(v)}`}
          onChange={(v) => setTrackSelection({ endTick: Math.round(v) * 24 })} />
        <Knob label="Fade in" size="small" value={view.fadeInTicks}
          min={0} max={384} step={6} defaultValue={0}
          format={(v) => `${Math.round(v)} ticks`}
          onChange={(v) => setTrackSelection({ fadeInTicks: Math.round(v) })} />
        <Knob label="Fade out" size="small" value={view.fadeOutTicks}
          min={0} max={384} step={6} defaultValue={0}
          format={(v) => `${Math.round(v)} ticks`}
          onChange={(v) => setTrackSelection({ fadeOutTicks: Math.round(v) })} />
      </div>
      <div className="row wrap">
        <label className="inline">Fade target
          <select value={view.fadeTarget}
            onChange={(e) => setTrackSelection({ fadeTarget: e.target.value as typeof view.fadeTarget })}>
            <option value="volume">Volume</option>
            <option value="filter">Filter</option>
            <option value="both">Both</option>
          </select></label>
        <button type="button" className={view.loopEnabled ? 'toggle on' : 'toggle'}
          aria-pressed={view.loopEnabled}
          onClick={() => setTrackSelection({
            loopEnabled: !view.loopEnabled,
            loopStartTick: view.startTick, loopEndTick: view.endTick,
          })}>
          Loop selection {view.loopEnabled ? 'on' : 'off'}
        </button>
        <span className="muted">
          Loop {stepOf(view.loopStartTick) + 1}–{stepOf(view.loopEndTick)} steps
        </span>
        <button type="button" onClick={() => applySelectionFades()}>
          Apply fades to {selected.length} selected notes
        </button>
        <button type="button" onClick={() => applySelectionFades(true)}>
          Preview fades
        </button>
        <button type="button" onClick={undoPhase3}>Undo last edit</button>
      </div>
      <div className="row wrap">
        <Knob label="Note probability" size="small" value={probability}
          min={0} max={1} step={0.01} defaultValue={1}
          format={(v) => `${Math.round(v * 100)}%${v === 0 ? ' (muted)' : ''}`}
          onChange={setProbability} />
        <button type="button"
          onClick={() => setNoteProbability(view.track, probability)}>
          Apply probability to selection
        </button>
        <button type="button"
          onClick={() => setNoteProbability(view.track, probability, true)}>
          Preview probability
        </button>
      </div>
      <p className="muted">Selection, loop, fades and probability edit the shared
        model (sent as <code>set_track_selection</code> / <code>set_selection_loop</code> /
        <code>apply_selection_fades</code> / <code>set_note_probability</code>);
        the banner says whether the unit applied them. Undo restores the last
        transform/range edit (one level).</p>
    </section>
  );
}

export function QuantizePanel() {
  const q = useStore((s) => s.state.quantize);
  const setQuantize = useStore((s) => s.setQuantize);
  const quantizeNotes = useStore((s) => s.quantizeNotes);
  const undoPhase3 = useStore((s) => s.undoPhase3);
  const view = useStore((s) => s.state.trackView);
  return (
    <section className="panel" aria-label="Quantize humanize spread">
      <div className="panel-head"><h2>Rec Quantize · Humanize · Spread</h2>
        <span className="muted">F05 · applies to track {view.track} selection</span></div>
      <div className="row wrap">
        <button type="button" className={q.recQuantizeEnabled ? 'toggle on' : 'toggle'}
          aria-pressed={q.recQuantizeEnabled}
          onClick={() => setQuantize({ recQuantizeEnabled: !q.recQuantizeEnabled })}>
          Rec quantize {q.recQuantizeEnabled ? 'on' : 'off'}
        </button>
        <label className="inline">Grid
          <select value={q.gridTicks}
            onChange={(e) => setQuantize({ gridTicks: Number(e.target.value) })}>
            <option value={96}>1/4</option>
            <option value={48}>1/8</option>
            <option value={24}>1/16</option>
            <option value={12}>1/32</option>
          </select></label>
      </div>
      <div className="knob-grid">
        <Knob label="Strength" value={q.strength} min={0} max={1} step={0.01}
          defaultValue={1} format={(v) => `${Math.round(v * 100)}%`}
          onChange={(v) => setQuantize({ strength: v })} />
        <Knob label="Swing" value={q.swing} min={0} max={0.75} step={0.01}
          defaultValue={0} format={(v) => `${Math.round(v * 100)}%`}
          onChange={(v) => setQuantize({ swing: v })} />
        <Knob label="Humanize time" value={q.humanizeTicks} min={0} max={48}
          step={1} defaultValue={6} format={(v) => `±${Math.round(v)} ticks`}
          onChange={(v) => setQuantize({ humanizeTicks: Math.round(v) })} />
        <Knob label="Humanize velocity" value={q.humanizeVelocity} min={0} max={32}
          step={1} defaultValue={8} format={(v) => `±${Math.round(v)}`}
          onChange={(v) => setQuantize({ humanizeVelocity: Math.round(v) })} />
        <Knob label="Humanize length" value={q.humanizeLengthTicks} min={0} max={48}
          step={1} defaultValue={0} format={(v) => `±${Math.round(v)} ticks`}
          onChange={(v) => setQuantize({ humanizeLengthTicks: Math.round(v) })} />
        <Knob label="Humanize seed" value={q.humanizeSeed} min={1} max={999}
          step={1} defaultValue={1} format={(v) => String(Math.round(v))}
          onChange={(v) => setQuantize({ humanizeSeed: Math.round(v) })} />
      </div>
      <div className="row wrap">
        <label className="inline">Spread mode
          <select value={q.spreadMode}
            onChange={(e) => setQuantize({ spreadMode: e.target.value as typeof q.spreadMode })}>
            <option value="tick">Tick (even redistribution)</option>
            <option value="tune">Tune (semitone spread)</option>
            <option value="slice">Slice</option>
          </select></label>
        {q.spreadMode === 'tune' && (
          <Knob label="Semitone spread" size="small" value={q.spreadSemitones}
            min={-24} max={24} step={1} defaultValue={12}
            format={(v) => `${Math.round(v)} st`}
            onChange={(v) => setQuantize({ spreadSemitones: Math.round(v) })} />)}
      </div>
      <div className="row wrap">
        <button type="button" onClick={() => quantizeNotes('quantize')}>Quantize selection</button>
        <button type="button" onClick={() => quantizeNotes('humanize')}>Humanize selection</button>
        <button type="button" onClick={() => quantizeNotes('spread')}>Spread selection</button>
        <button type="button" onClick={() => quantizeNotes('quantize', true)}>Preview quantize</button>
        <button type="button" onClick={() => quantizeNotes('humanize', true)}>Preview humanize</button>
        <button type="button" onClick={() => quantizeNotes('spread', true)}>Preview spread</button>
        <button type="button" onClick={undoPhase3}>Undo last edit</button>
      </div>
      <p className="muted">Humanize is deterministic: the same seed always
        gives the same offsets, so a take can be reproduced exactly.
        Spread redistributes the selected notes by tick, tune or slice,
        keeping their order. All three are model edits until the unit
        sequence hook is pinned.</p>
    </section>
  );
}

export function SequencesSongPanel() {
  const state = useStore((s) => s.state);
  const selectSequence = useStore((s) => s.selectSequence);
  const createSequence = useStore((s) => s.createSequence);
  const renameSequence = useStore((s) => s.renameSequence);
  const duplicateSequence = useStore((s) => s.duplicateSequence);
  const deleteSequence = useStore((s) => s.deleteSequence);
  const addSongStep = useStore((s) => s.addSongStep);
  const removeSongStep = useStore((s) => s.removeSongStep);
  const moveSongStep = useStore((s) => s.moveSongStep);
  const updateSongStep = useStore((s) => s.updateSongStep);
  const clearSong = useStore((s) => s.clearSong);
  const playSong = useStore((s) => s.playSong);
  const setMutes = useStore((s) => s.setMutes);
  const setSolo = useStore((s) => s.setSolo);
  const clearMutes = useStore((s) => s.clearMutes);
  const [nameDraft, setNameDraft] = useState('');
  const current = state.sequences.find((q) => q.id === state.transport.sequence);
  const totalSongBars = state.song.reduce((sum, step) => {
    const seq = state.sequences.find((q) => q.id === step.sequence);
    return sum + (seq ? seq.bars * step.repeats : 0);
  }, 0);
  return (
    <section className="panel" aria-label="Sequences song and mutes">
      <div className="panel-head"><h2>Sequences · Song · Mutes</h2>
        <span className="muted">F17/F18 · mutes are stored per sequence and recalled on switch</span></div>
      <div className="sequence-list">
        {state.sequences.map((seq) => (
          <div key={seq.id}
            className={`sequence-row${seq.id === state.transport.sequence ? ' selected' : ''}`}>
            <button type="button" className="strip-name"
              onClick={() => selectSequence(seq.id)}
              aria-current={seq.id === state.transport.sequence ? 'true' : undefined}>
              {seq.id}. {seq.name} <small>{seq.bars} bars</small>
            </button>
            <span className="row small wrap">
              <button type="button" onClick={() => duplicateSequence(seq.id)}>Duplicate</button>
              <button type="button" onClick={() => addSongStep(seq.id)}>Add to song</button>
              <button type="button" className="danger"
                disabled={state.sequences.length <= 1}
                onClick={() => { deleteSequence(seq.id); }}>
                Delete</button>
            </span>
          </div>
        ))}
      </div>
      <div className="row wrap">
        <button type="button" onClick={createSequence}>New sequence</button>
        <form className="row wrap" onSubmit={(e) => {
          e.preventDefault();
          if (current) renameSequence(current.id, nameDraft);
          setNameDraft('');
        }}>
          <label className="inline">Rename current
            <input value={nameDraft} maxLength={40}
              placeholder={current?.name ?? ''}
              onChange={(e) => setNameDraft(e.target.value)} /></label>
          <button type="submit" disabled={!nameDraft.trim()}>Rename</button>
        </form>
      </div>

      <h3>Song chain {totalSongBars > 0 && <span className="muted">({totalSongBars} bars total)</span>}</h3>
      {state.song.length === 0
        ? <p className="muted">No song steps yet — use “Add to song” on a sequence.</p>
        : <ol className="song-list">
            {state.song.map((step, i) => {
              const seq = state.sequences.find((q) => q.id === step.sequence);
              const isCurrent = state.songPlaying && state.songCurrent === step.id;
              const isNext = state.songNext === step.id;
              const isSelected = state.songSelected === step.id;
              return (
                <li key={step.id} className="song-row">
                  <span>{i + 1}. {seq ? seq.name : `Sequence ${step.sequence}`}
                    {' '}×{step.repeats}{seq ? ` · ${seq.bars * step.repeats} bars` : ''}
                    {step.hold ? ' · hold' : ''}{step.tempoBpm > 0 ? ` · ${step.tempoBpm} BPM` : ''}
                    {step.mode === 'once' ? ' · once' : ' · loop'}
                    {isCurrent && <span className="badge ok"> current</span>}
                    {isNext && <span className="badge"> next</span>}
                    {isSelected && <span className="badge"> selected</span>}</span>
                  <span className="row small wrap">
                    <label className="inline">×
                      <input type="number" min={1} max={64} value={step.repeats}
                        aria-label={`Repeats for song step ${i + 1}`}
                        onChange={(e) => updateSongStep(step.id, {
                          repeats: Math.max(1, Math.min(64, Number(e.target.value) || 1)),
                        })} /></label>
                    <button type="button" className={step.hold ? 'toggle on' : 'toggle'}
                      aria-pressed={step.hold}
                      onClick={() => updateSongStep(step.id, { hold: !step.hold })}>
                      Hold {step.hold ? 'on' : 'off'}</button>
                    <label className="inline">Tempo
                      <input type="number" min={0} max={300} value={step.tempoBpm}
                        aria-label={`Per-step tempo for song step ${i + 1}, 0 follows transport`}
                        onChange={(e) => updateSongStep(step.id, {
                          tempoBpm: Math.max(0, Math.min(300, Number(e.target.value) || 0)),
                        })} /></label>
                    <select value={step.mode}
                      aria-label={`Mode for song step ${i + 1}`}
                      onChange={(e) => updateSongStep(step.id, {
                        mode: e.target.value === 'once' ? 'once' : 'loop',
                      })}>
                      <option value="loop">Loop</option>
                      <option value="once">Once</option>
                    </select>
                    <button type="button" disabled={i === 0}
                      onClick={() => moveSongStep(step.id, i - 1)}
                      aria-label={`Move song step ${i + 1} up`}>↑</button>
                    <button type="button" disabled={i === state.song.length - 1}
                      onClick={() => moveSongStep(step.id, i + 1)}
                      aria-label={`Move song step ${i + 1} down`}>↓</button>
                    <button type="button" onClick={() => removeSongStep(step.id)}>Remove</button>
                  </span>
                </li>
              );
            })}
          </ol>}
      <div className="row wrap">
        <button type="button" className="primary" disabled={state.song.length === 0}
          onClick={playSong}>Play song</button>
        <button type="button" disabled={state.song.length === 0}
          onClick={() => {
            if (window.confirm('Clear the whole song chain?')) clearSong();
          }}>Clear song</button>
        {state.songPlaying && <span className="badge ok">Song playing (model)</span>}
      </div>

      <h3>Mutes — {current?.name ?? 'current sequence'}</h3>
      <div className="mute-grid">
        {state.tracks.map((t) => (
          <span key={t.id} className="row small">
            <button type="button"
              className={t.mute ? 'toggle on' : 'toggle'} aria-pressed={t.mute}
              title={`${t.name} mute (stored on this sequence)`}
              onClick={() => setMutes({ [t.id]: !t.mute })}>
              {t.id} {t.name}
            </button>
            <button type="button" className={t.solo ? 'toggle on' : 'toggle'}
              aria-pressed={t.solo}
              title={`${t.name} solo (stored on this sequence)`}
              onClick={() => setSolo(t.id, !t.solo)}>
              S
            </button>
          </span>
        ))}
      </div>
      <div className="row wrap">
        <button type="button" onClick={clearMutes}>Clear all mutes</button>
        <span className="muted">Switch sequence and back: these mutes and solos recall.
          Queue timing: at-sequence-switch (model).</span>
      </div>
    </section>
  );
}

export function MetronomePanel() {
  const metronome = useStore((s) => s.state.metronome);
  const bpm = useStore((s) => s.state.transport.bpm);
  const bars = useStore((s) => s.state.transport.bars);
  const setMetronome = useStore((s) => s.setMetronome);
  const note = useStore((s) => s.note);
  const schedule: { bar: number; beat: number; sound: string; countIn: boolean }[] = [];
  for (let b = 0; b < metronome.countInBars + 1; b++) {
    for (let beat = 1; beat <= 4; beat++) {
      schedule.push({
        bar: b - metronome.countInBars, beat,
        sound: beat % 2 === 1 ? 'kick' : 'snare',
        countIn: b < metronome.countInBars,
      });
    }
  }
  const sourceToggle = (key: 'pads' | 'sequence' | 'song', label: string) => (
    <button type="button"
      className={metronome.sources[key] ? 'toggle on' : 'toggle'}
      aria-pressed={metronome.sources[key]}
      onClick={() => setMetronome({
        sources: { ...metronome.sources, [key]: !metronome.sources[key] },
      })}>{label}</button>
  );
  return (
    <section className="panel" aria-label="Metronome">
      <div className="panel-head"><h2>Metronome</h2>
        <span className="muted">F19 · global click whenever playback is triggered</span></div>
      <div className="row wrap">
        <button type="button" className={metronome.on ? 'toggle on' : 'toggle'}
          aria-pressed={metronome.on}
          onClick={() => setMetronome({ on: !metronome.on })}>
          Metronome {metronome.on ? 'on' : 'off'}
        </button>
        <button type="button" className={metronome.global ? 'toggle on' : 'toggle'}
          aria-pressed={metronome.global}
          onClick={() => setMetronome({ global: !metronome.global })}>
          Whenever playback is triggered {metronome.global ? 'on' : 'off'}
        </button>
        <label className="inline">Count-in
          <select value={metronome.countInBars}
            onChange={(e) => setMetronome({ countInBars: Number(e.target.value) })}>
            <option value={0}>Off</option>
            <option value={1}>1 bar</option>
            <option value={2}>2 bars</option>
          </select></label>
      </div>
      <div className="row wrap">
        <span className="muted">Click on:</span>
        {sourceToggle('pads', 'Pads')}
        {sourceToggle('sequence', 'Sequence')}
        {sourceToggle('song', 'Song')}
        <Knob label="Click volume" value={metronome.volume} min={0} max={1}
          step={0.01} defaultValue={0.5}
          format={(v) => `${Math.round(v * 100)}%`}
          onChange={(v) => setMetronome({ volume: v })} />
      </div>
      <p className="muted">
        Kick on odd beats (1, 3), snare on even beats (2, 4), at {bpm} BPM.
        Count-in is {metronome.countInBars} bar{metronome.countInBars === 1 ? '' : 's'} before
        playback ({bars}-bar sequence). The click is <strong>monitor-only</strong>:
        it must stay out of USB/line recordings, so routing it into a
        recording is not offered until the click path is pinned on hardware.
      </p>
      <div className="click-schedule" role="table" aria-label="Click schedule preview">
        {schedule.map((c, i) => (
          <span key={i} className={`click-cell${c.countIn ? ' count-in' : ''} ${c.sound}`}>
            <strong>{c.sound}</strong>
            <small>{c.countIn ? `count-in bar ${c.bar + metronome.countInBars + 1}` : 'bar 1'} · beat {c.beat}</small>
          </span>
        ))}
      </div>
      <div className="row wrap">
        <button type="button" onClick={() => {
          previewMetronomeSchedule(bpm, 1, metronome.countInBars, metronome.volume);
          note('Metronome schedule preview playing in this browser (count-in + 1 bar).');
        }}>Preview count-in + 1 bar (browser)</button>
      </div>
    </section>
  );
}

export function AutomationPanel() {
  const tracks = useStore((s) => s.state.tracks);
  const view = useStore((s) => s.state.trackView);
  const addAutomationPoint = useStore((s) => s.addAutomationPoint);
  const eraseAutomation = useStore((s) => s.eraseAutomation);
  const previewAutomationErase = useStore((s) => s.previewAutomationErase);
  const clearAutomationLane = useStore((s) => s.clearAutomationLane);
  const [param, setParam] = useState('volume');
  const [name, setName] = useState('');
  const [type, setType] = useState('');
  const [owner, setOwner] = useState('');
  const [tick, setTick] = useState(0);
  const [value, setValue] = useState(0.8);
  const track = tracks.find((t) => t.id === view.track) ?? tracks[0];
  if (!track) return null;
  const points = track.automation.filter((a) => a.param === param);
  return (
    <section className="panel" aria-label="Automation">
      <div className="panel-head"><h2>Automation</h2>
        <span className="muted">F23 · track {track.id} {track.name} · erase inside the Track View selection</span></div>
      <div className="row wrap">
        <label className="inline">Parameter
          <select value={param} onChange={(e) => setParam(e.target.value)}>
            {['volume', 'pan', 'filter', 'resonance'].map((p) => (
              <option key={p} value={p}>{p}</option>))}
          </select></label>
        {/* 0.3.34 item 37: selecting a parameter selects its lane when
            the lane exists; the lane is auto-created by the first
            added point. */}
        <span className="muted" aria-live="polite">
          {points.length > 0
            ? `${param} lane selected (${points.length} point${points.length === 1 ? '' : 's'}).`
            : `No ${param} lane yet — the first added point creates it.`}
        </span>
        {/* Click-to-add lane strip: click adds a point at that tick. */}
        <div className="automation-lane-strip" role="group"
          aria-label={`${param} lane — click to add a point`}
          onClick={(e) => {
            const el = e.currentTarget;
            const r = el.getBoundingClientRect();
            const frac = Math.min(1, Math.max(0, (e.clientX - r.left) / r.width));
            const tick = Math.min(1536, Math.round(frac * 1536 / 24) * 24);
            addAutomationPoint(track.id, param, tick, value,
              name.trim() || undefined, type.trim() || undefined,
              owner.trim() || undefined);
          }}>
          {points.map((a) => (
            <span key={a.id} className="automation-lane-point"
              style={{ left: `${Math.min(100, Math.max(0, a.tick / 1536 * 100))}%` }}
              title={`step ${stepOf(a.tick) + 1} · ${Math.round(a.value * 100)}%`} />
          ))}
        </div>
        <label className="inline">Name
          <input value={name} maxLength={64} placeholder={param}
            onChange={(e) => setName(e.target.value)} /></label>
        <label className="inline">Type
          <input value={type} maxLength={64} placeholder="unknown"
            onChange={(e) => setType(e.target.value)} /></label>
        <label className="inline">Owner
          <input value={owner} maxLength={64} placeholder="unknown"
            onChange={(e) => setOwner(e.target.value)} /></label>
        <Knob label="Tick" size="small" value={tick} min={0} max={1536} step={24}
          defaultValue={0} format={(v) => `step ${Math.round(v / 24) + 1}`}
          onChange={(v) => setTick(Math.round(v))} />
        <Knob label="Value" size="small" value={value} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          onChange={setValue} />
        <button type="button"
          onClick={() => addAutomationPoint(track.id, param, tick, value,
            name.trim() || undefined, type.trim() || undefined,
            owner.trim() || undefined)}>
          Add point
        </button>
      </div>
      {points.length === 0
        ? <p className="muted">No {param} automation points on this track yet.</p>
        : <ul className="automation-list">
            {points.map((a) => (
              <li key={a.id}>
                {a.name} ({a.param}) · type {a.type} · owner {a.owner} ·
                step {stepOf(a.tick) + 1} (tick {a.tick}) · {Math.round(a.value * 100)}%
              </li>
            ))}
          </ul>}
      <div className="row wrap">
        <button type="button"
          onClick={() => previewAutomationErase(track.id, param,
            view.startTick, view.endTick)}>
          Preview erase {param} in selection
        </button>
        <button type="button" className="danger" disabled={points.length === 0}
          onClick={() => {
            eraseAutomation(track.id, param, view.startTick, view.endTick);
          }}>
          Erase {param} in selection
        </button>
        <button type="button" className="danger" disabled={points.length === 0}
          onClick={() => {
            clearAutomationLane(track.id, param);
          }}>
          Clear {param} lane
        </button>
      </div>
      <p className="muted">Erasing filters by track + parameter only
        (collision-safe); thinning is not supported and the count-in gate
        is unmeasured. Model edits (<code>erase_automation</code> /
        <code>clear_automation</code>) until the unit automation hook is
        pinned.</p>
    </section>
  );
}

const MCP_HTTP_HEALTH = 'http://127.0.0.1:47822/health';

export function SettingsPanel() {
  const mode = useStore((s) => s.mode);
  const unitUrl = useStore((s) => s.unitUrl);
  const setUnitUrl = useStore((s) => s.setUnitUrl);
  const connect = useStore((s) => s.connect);
  const status = useStore((s) => s.status);
  const state = useStore((s) => s.state);
  const note = useStore((s) => s.note);
  const [mcpStatus, setMcpStatus] = useState(
    'Not checked yet. The MCP server runs on this computer, so the unit cannot see MCP clients; press Check.');
  const unitBase = unitUrl.replace(/\/+$/, '');
  const installerUrl = `${unitBase}/api/mcp-pc/wingman-mcp-pc.zip`;
  const clientConfig = JSON.stringify({
    mcpServers: {
      'wingman-qol': {
        command: 'node',
        args: ['%LOCALAPPDATA%\\WingmanQOL\\mcp\\index.mjs'],
        env: { UNIT_URL: unitBase },
      },
    },
  }, null, 2);
  const checkMcp = async () => {
    setMcpStatus('Checking…');
    const parts: string[] = [];
    try {
      const ctrl = new AbortController();
      const timer = window.setTimeout(() => ctrl.abort(), 1500);
      const r = await fetch(MCP_HTTP_HEALTH, { signal: ctrl.signal });
      window.clearTimeout(timer);
      if (r.ok) {
        const health = await r.json() as { mode?: string; tools?: number };
        parts.push(`Local MCP HTTP server answering on 127.0.0.1:47822 (mode ${health.mode ?? '?'}, ${health.tools ?? '?'} tools).`);
      } else {
        parts.push(`Local MCP HTTP endpoint answered ${r.status}.`);
      }
    } catch {
      parts.push('No local MCP HTTP server answering on 127.0.0.1:47822. That is normal for stdio clients: the client starts the server itself, and that connection is not visible from here.');
    }
    if (mode === 'connected') {
      try {
        const r = await fetch(`${unitBase}/api/mcp/status`);
        if (r.ok) {
          const body = await r.json() as {
            serviceReachable?: boolean; companionEventClients?: number;
            mcpClientStatus?: string;
          };
          parts.push(`Unit service reachable: ${String(body.serviceReachable)}; companion event clients: ${body.companionEventClients ?? '?'}. MCP client: ${body.mcpClientStatus ?? 'unknown from unit'}.`);
        } else {
          parts.push(`Unit MCP status endpoint answered ${r.status} (older service?).`);
        }
      } catch {
        parts.push('Unit MCP status endpoint unreachable.');
      }
    } else {
      parts.push('Unit not connected, so unit-side MCP status is unavailable.');
    }
    setMcpStatus(parts.join(' '));
  };
  return (
    <section className="panel" aria-label="Settings">
      <div className="panel-head"><h2>Settings</h2>
        <span className="muted">connection · page sync · MCP</span></div>

      <h3>Unit connection</h3>
      <form className="row wrap" onSubmit={(e) => { e.preventDefault(); void connect(); }}>
        <label className="inline">Unit
          <input value={unitUrl} onChange={(e) => setUnitUrl(e.target.value)}
            placeholder="https://192.168.155.1:7443" /></label>
        <button type="submit">Connect</button>
        <span className={mode === 'connected' ? 'badge ok' : 'badge warn-badge'}>
          {mode === 'connected' ? 'Unit connected' : 'Disconnected — auto-retrying every 4 s'}</span>
      </form>
      <p className="muted" aria-live="polite">{status} · firmware {state.unit.firmware}
        {' '}· mod {state.unit.modVersion}. No auth: the API is reachable only
        over the USB network link; anyone with USB access to the unit can use it.</p>
      <p className="muted">Page sync: companion <strong>{state.companionPage}</strong>,
        unit <strong>{state.mpcPage}</strong>, sync applied: {String(state.pageSyncApplied)}.
        {' '}{state.pageSyncReason}</p>

      <h3>MIDI control of the unit (pads · transport · sequence)</h3>
      <p>
        WingmanQOL triggers pads, transport and sequence select through
        the unit's own MIDI input — no internal hooks. Pads are channel 1
        notes 36–51. Stock MIDI settings (MIDI Port: USB, Pad MIDI In,
        MIDI Sync In, Receive Program Change) are set once on the unit
        itself (Settings → MIDI) and stay in effect standalone, with or
        without this companion. The route to stock is auto-detected:
      </p>
      <div className="row wrap">
        <span className={state.midi.backendAvailable ? 'badge ok' : 'badge'}>
          {state.midi.backendAvailable
            ? `MIDI route to stock found${state.midi.stockClientName ? ` (${state.midi.stockClientName})` : ''}`
            : 'MIDI route to stock not detected'}</span>
        <span className={state.midi.ready ? 'badge ok' : 'badge'}>
          {state.midi.ready ? 'MIDI control ready' : 'MIDI control not ready'}</span>
      </div>
      <p className="muted">
        Standalone note: companion Play starts the unit following MIDI
        clock from the WingmanQOL service on the unit; press Stop here
        (or in MCP) to end it. Everything else — pads, sequences — is
        plain stock behaviour and keeps working without the companion.
      </p>

      <h3>MCP — control the unit from an AI client</h3>
      <p>
        WingmanQOL includes an MCP server ({MCP_TOOLS.length} tools: state,
        transport, tracks, notes, chop, tuner, sequences, song, mutes,
        metronome, automation, page sync). It runs <strong>on your
        computer</strong> and talks to the unit over the USB network link at{' '}
        <code>{unitBase}</code>. Destructive tools need <code>confirm: true</code>;
        pads/transport/sequence report <code>applied: true</code> when the
        MIDI route above is ready; model-side changes report their status
        plainly.
      </p>
      <div className="row wrap">
        <button type="button" onClick={() => void checkMcp()}>Check MCP connection status</button>
        <span aria-live="polite">{mcpStatus}</span>
      </div>
      <h4>Install the MCP server on this computer</h4>
      <ol className="settings-steps">
        <li>Download the installer package from the unit:
          {' '}<a href={installerUrl} download>wingman-mcp-pc.zip</a>
          {' '}(also on the card under <code>WingmanQOL/mcp-pc/</code>;
          the link only works once a unit is connected).</li>
        <li>Unzip it, keeping the folder layout, and read its README.</li>
        <li>Prerequisite: <strong>Node.js 18 or newer</strong> on this computer
          for the MCP server. If Node is missing, the installer offers a
          guided official Node download (portable, user-folder only, your
          confirmation first) instead of just stopping.</li>
        <li>Run the guided installer yourself — it prints its plan and
          asks you to type <code>INSTALL</code> before writing anything.
          Nothing installs silently, and it never edits your MCP client
          config for you.</li>
        <li>Merge the client config below into your MCP client, restart
          the client, and the <code>wingman-qol</code> tools should appear.
          The installer also writes an example config with the real
          installed path filled in.</li>
      </ol>
      <div className="row wrap">
        <strong>Client config (copy-paste)</strong>
        <button type="button" onClick={() => {
          void navigator.clipboard?.writeText(clientConfig);
          note('MCP client config copied.');
        }}>Copy config</button>
      </div>
      <pre className="config-snippet">{clientConfig}</pre>
      <p className="muted">
        Card note: <code>READ-FIRST.md</code> on the card is the install
        guide — it includes the MCP section and the same download steps.
        If <code>wingman.local</code> does not resolve, keep using the USB
        fallback address <code>192.168.155.1</code>.
      </p>
      <details>
        <summary>{MCP_TOOLS.length} MCP tools</summary>
        <ul className="tool-list">{MCP_TOOLS.map((t) => <li key={t}><code>{t}</code></li>)}</ul>
      </details>

      <h3>Service &amp; Security Controls</h3>
      <div className="row wrap">
        <span className="badge ok">Service Default: ON</span>
        <span className="badge ok">HTTPS :7443 Default: ON (HTTP 7411 removed)</span>
        <span className="badge">
          Remote Screen password: {(state.wingman0336.settings as Record<string, unknown> | undefined)?.remoteScreenPasswordConfigured ? 'Configured on unit' : 'Set on unit Settings -> Dev Enhancements (never shown here)'}
        </span>
        <button type="button" className="danger" onClick={() => {
          if (!window.confirm('Erase All Wingman model edits and restore default settings?')) return;
          note('Restoring default model/settings.');
          window.location.reload();
        }}>Erase All / Restore Defaults</button>
      </div>

      <h3>Grouped settings</h3>
      <p className="muted">Tuner, key detection, metronome, count-in and
        Debug Black Box live here; they no longer have their own
        sidebar pages.</p>
      <TunerPanel />
      <MetronomePanel />
      <DebugBlackBoxPanel />
    </section>
  );
}
