import { useState } from 'react';
import { useStore } from '../store';
import { MCP_TOOLS } from '../types';
import { previewMetronomeSchedule } from '../audio';
import Knob from './Knob';

/* Phase 3 panels: F04 Track View selection/loop/fades, F05 rec
 * quantize/humanize/spread, F17 sequences/song, F18 mutes, F19
 * global metronome, F23 erasing automation, plus Settings with MCP
 * discoverability. All stock-facing changes are model-only until
 * the unit hooks are pinned; the banner reports applied:false. */

const stepOf = (tick: number) => Math.floor(tick / 24);

interface ButtonsCapturePlan {
  markerSent?: boolean;
  logPath?: string;
  observedNotes?: number[];
  missingNotes?: number[];
  cc19Observed?: boolean;
  correlatedTxLeds?: Record<string, number[]>;
  protocol?: { step: number; label: string; safety: string; instruction: string }[];
  safety?: string;
}

export function Phase3StatusPanel() {
  const command = useStore((s) => s.command);
  const note = useStore((s) => s.note);
  const padBank = useStore((s) => s.state.padBank);
  const unmeasured = useStore((s) => s.state.surface.unmeasuredObserved);
  const [capture, setCapture] = useState('');
  const [confirmText, setConfirmText] = useState('');
  const [buttonsPlan, setButtonsPlan] = useState<ButtonsCapturePlan | null>(null);
  const items: [number, string, string, string][] = [
    [1,'Track View selection/loop/fades','model-only','Throwaway: SEQ, select small range, loop it, fade only if labelled, save/reload throwaway, report screen each step.'],
    [2,'Rec Quantize/Humanize/Spread','model-only','Throwaway: record PAD1 off-grid, open stock Time Correct/quantize as labelled, apply 1/16, play back, report timing.'],
    [3,'Sequences and Song','partial: MIDI start','Throwaway Seq1+Seq2, stock Song chain Seq1 x1 then Seq2 x1, PLAY, report sequence at each bar, STOP.'],
    [4,'Mutes per sequence','model-only','Throwaway: mute PAD1 in Seq1, switch Seq2, mute PAD2, switch back, report lights each time.'],
    [5,'Metronome and count-in','model + browser preview','Throwaway: enable stock click/count-in as labelled, PLAY 1-bar then 2-bar count-in, record throwaway take, report click in take.'],
    [6,'Erasing automation','model-only','Throwaway: record K1 movement, play back, hold ERASE + move K1, play back, report movement gone/notes remain.'],
    [7,'Page following','partial: Sample/Sequence proven','Stop playback. One button at a time: SAMPLE, SEQ, PAD FX, KNOB FX, then labelled page buttons only if chosen. Report screen each press.'],
    [8,'PAD BANK + pad bank','partial: synthetic hold built','Note bank, companion hold PAD BANK, tap PAD5, release, report bank/screen/lights/indicator. Physical tap cycles.'],
  ];
  return <section className="panel" aria-label="Phase 3 status">
    <div className="panel-head"><h2>Phase 3 items 1–8</h2><span className="muted">honest route status · capture + confirmation · Reboot B2 disabled</span></div>
    <p className="muted">Device bank: <strong>{padBank.letter}</strong> · {padBank.source}. PAD BANK measured ch1 note 35; held pads 1–8 choose A–H.</p>
    <ol className="song-list">{items.map(([n,title,status,actions])=>(
      <li key={n} className="song-row"><span>{n}. {title}<br/><small className="muted">{actions}</small></span>
      <span className="row wrap"><span className="badge">{status}</span>
      <button type="button" onClick={()=>{setCapture(`Capture item ${n} marker sent. Safety: throwaway only where stated. ${actions} Report screen/lights exactly; log evidence is read after marker.`);void command({type:'phase3_capture',item:n},(s)=>s);note(`Phase 3 capture item ${n} marker sent; no identity guessed.`);}}>Capture {n}</button>
      <button type="button" onClick={()=>{setConfirmText(`Confirm item ${n}: verdict unknown until evidence. Automated where safe: synthetic measured presses, Mirror, LED/surface log, API state, project compare, audio timing/level. Manual prompts: screen names, lights, ear timing, conditional setup, first throwaway proof. Safety: ${actions}`);void command({type:'phase3_confirm',item:n},(s)=>s);note(`Phase 3 confirmation item ${n} plan requested; verdict unknown until evidence.`);}}>Confirm {n}</button></span></li>))}
    </ol>
    <div className="row wrap"><button type="button" onClick={()=>{void command({type:'phase3_status'},(s)=>s);note('Phase 3 status requested; nothing sent to unit.');}}>Check Phase 3 status</button>
    <button type="button" onClick={()=>{setConfirmText('Confirm all groups 1-8: manual-first consolidated confirmation. Documented stock behaviour and prior proof are not retested. Only unknown Wingman claims need evidence; verdict unknown until evidence. Model-only stays not applied until unit evidence proves change.');void command({type:'phase3_confirm_all'},(s)=>s);note('Phase 3 confirmation for all groups requested; verdicts unknown until evidence.');}}>Confirm all 1–8</button>
    <button type="button" onClick={()=>{void command({type:'get_pad_bank'},(s)=>s);note('Device bank requested from stock LED truth.');}}>Check device bank</button>
    <button type="button" onClick={()=>{void command({type:'capture_buttons_plan'},(s)=>s).then((res)=>{if(res?.result)setButtonsPlan(res.result as ButtonsCapturePlan);});note('Capture complete; remaining routes requested.');}}>Capture Plan / Remaining Routes</button></div>
    {capture && <p role="status">{capture}</p>}
    {confirmText && <p role="status">{confirmText}</p>}
    <div className="callout" aria-label="11-button capture status">
      <strong>11-Button &amp; MAIN VOLUME CC19 — capture complete</strong>
      <p className="muted">
        Live observed Ch1 notes: {unmeasured.notes.length ? unmeasured.notes.join(', ') : 'none yet'} ·
        Missing: {unmeasured.missingNotes.length ? unmeasured.missingNotes.join(', ') : 'none'} ·
        MAIN VOLUME CC19 measured · Remaining: REC GAIN unknown-CC, SHIFT+button, LED TX, popup/mode/overlay, synthetic proof
      </p>
      {buttonsPlan && (
        <div>
          <p className="muted">{buttonsPlan.safety}</p>
          <p className="muted">
            Log scan ({buttonsPlan.logPath ?? 'none'}): observed [{buttonsPlan.observedNotes?.join(', ') || 'none'}],
            missing [{buttonsPlan.missingNotes?.join(', ') || 'none'}],
            CC 19: {buttonsPlan.cc19Observed ? 'seen' : 'missing'}
            {buttonsPlan.correlatedTxLeds && Object.keys(buttonsPlan.correlatedTxLeds).length > 0
              ? ` · TX LED CCs: ${JSON.stringify(buttonsPlan.correlatedTxLeds)}`
              : ''}
          </p>
          {buttonsPlan.protocol && (
            <ol className="song-list">{buttonsPlan.protocol.map((st) => (
              <li key={st.step} className="song-row">
                <span><strong>{st.step}. {st.label}</strong> <small className="badge">{st.safety}</small><br /><small className="muted">{st.instruction}</small></span>
              </li>))}
            </ol>)}
        </div>)}
    </div>
    <p className="muted">Capture and confirmation markers send no control and are queued so rapid markers are not lost. Manuals and prior proof are checked first; documented stock behaviour is not retested. Confirmation verdict is pass, fail, or unknown only after evidence for the unknown Wingman claim. Model-only stays model-only until throwaway hardware proof.</p>
  </section>;
}

export function TrackViewPhase3Panel() {
  const view = useStore((s) => s.state.trackView);
  const tracks = useStore((s) => s.state.tracks);
  const bars = useStore((s) => s.state.transport.bars);
  const setTrackSelection = useStore((s) => s.setTrackSelection);
  const applySelectionFades = useStore((s) => s.applySelectionFades);
  const totalSteps = bars * 16;
  const track = tracks.find((t) => t.id === view.track);
  const selected = track?.notes.filter(
    (n) => n.startTick >= view.startTick && n.startTick < view.endTick) ?? [];
  return (
    <section className="panel" aria-label="Track View selection">
      <div className="panel-head"><h2>Track View — selection, loop, fades</h2>
        <span className="muted">F04 · track {view.track} {track?.name ?? ''} · {selected.length} notes selected</span></div>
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
        <button type="button" onClick={applySelectionFades}>
          Apply fades to {selected.length} selected notes
        </button>
      </div>
      <p className="muted">Selection, loop and fades edit the shared model
        (sent as <code>set_track_selection</code> / <code>set_selection_loop</code> /
        <code>apply_selection_fades</code>); the banner says whether the unit applied them.</p>
    </section>
  );
}

export function QuantizePanel() {
  const q = useStore((s) => s.state.quantize);
  const setQuantize = useStore((s) => s.setQuantize);
  const quantizeNotes = useStore((s) => s.quantizeNotes);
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
        <Knob label="Humanize seed" value={q.humanizeSeed} min={1} max={999}
          step={1} defaultValue={1} format={(v) => String(Math.round(v))}
          onChange={(v) => setQuantize({ humanizeSeed: Math.round(v) })} />
      </div>
      <div className="row wrap">
        <button type="button" onClick={() => quantizeNotes('quantize')}>Quantize selection</button>
        <button type="button" onClick={() => quantizeNotes('humanize')}>Humanize selection</button>
        <button type="button" onClick={() => quantizeNotes('spread')}>Spread selection evenly</button>
      </div>
      <p className="muted">Humanize is deterministic: the same seed always
        gives the same offsets, so a take can be reproduced exactly.
        Spread redistributes the selected notes evenly across the
        selection, keeping their order. All three are model edits until
        the unit sequence hook is pinned.</p>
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
  const clearSong = useStore((s) => s.clearSong);
  const playSong = useStore((s) => s.playSong);
  const setMutes = useStore((s) => s.setMutes);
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
                onClick={() => {
                  if (window.confirm(`Delete sequence ${seq.id} (${seq.name})? Song steps using it are removed too.`)) {
                    deleteSequence(seq.id);
                  }
                }}>Delete</button>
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
              return (
                <li key={step.id} className="song-row">
                  <span>{i + 1}. {seq ? seq.name : `Sequence ${step.sequence}`}
                    {' '}×{step.repeats}{seq ? ` · ${seq.bars * step.repeats} bars` : ''}</span>
                  <span className="row small">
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
          <button key={t.id} type="button"
            className={t.mute ? 'toggle on' : 'toggle'} aria-pressed={t.mute}
            title={`${t.name} mute (stored on this sequence)`}
            onClick={() => setMutes({ [t.id]: !t.mute })}>
            {t.id} {t.name}
          </button>
        ))}
      </div>
      <div className="row wrap">
        <button type="button" onClick={clearMutes}>Clear all mutes</button>
        <span className="muted">Switch sequence and back: these mutes recall.</span>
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
  const [param, setParam] = useState('volume');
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
        <Knob label="Tick" size="small" value={tick} min={0} max={1536} step={24}
          defaultValue={0} format={(v) => `step ${Math.round(v / 24) + 1}`}
          onChange={(v) => setTick(Math.round(v))} />
        <Knob label="Value" size="small" value={value} min={0} max={1} step={0.01}
          defaultValue={0.8} format={(v) => `${Math.round(v * 100)}%`}
          onChange={setValue} />
        <button type="button"
          onClick={() => addAutomationPoint(track.id, param, tick, value)}>
          Add point
        </button>
      </div>
      {points.length === 0
        ? <p className="muted">No {param} automation points on this track yet.</p>
        : <ul className="automation-list">
            {points.map((a) => (
              <li key={a.id}>
                {a.param} · step {stepOf(a.tick) + 1} (tick {a.tick}) · {Math.round(a.value * 100)}%
              </li>
            ))}
          </ul>}
      <div className="row wrap">
        <button type="button" className="danger" disabled={points.length === 0}
          onClick={() => {
            if (window.confirm(
              `Erase ${param} automation on track ${track.id} between steps ${stepOf(view.startTick) + 1} and ${stepOf(view.endTick)}?`)) {
              eraseAutomation(track.id, param, view.startTick, view.endTick);
            }
          }}>
          Erase {param} in selection
        </button>
        <span className="muted">Erasing is a model edit (confirm-gated,
          <code>erase_automation</code>) until the unit automation hook is pinned.</span>
      </div>
    </section>
  );
}

const MCP_HTTP_HEALTH = 'http://127.0.0.1:47822/health';

export function SettingsPanel() {
  const mode = useStore((s) => s.mode);
  const unitUrl = useStore((s) => s.unitUrl);
  const setUnitUrl = useStore((s) => s.setUnitUrl);
  const connect = useStore((s) => s.connect);
  const useMock = useStore((s) => s.useMock);
  const status = useStore((s) => s.status);
  const state = useStore((s) => s.state);
  const note = useStore((s) => s.note);
  const setMidiSetting = useStore((s) => s.setMidiSetting);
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
      parts.push('Unit not connected (mock mode), so unit-side MCP status is unavailable.');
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
            placeholder="http://192.168.155.1:7411" /></label>
        <button type="submit">Connect</button>
        <button type="button" onClick={useMock}>Use mock</button>
        <span className={mode === 'connected' ? 'badge ok' : 'badge'}>
          {mode === 'connected' ? 'Unit connected' : 'Mock mode'}</span>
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
        notes 36–51. This needs four stock settings, set <strong>on the
        unit itself</strong> (Settings → MIDI); they stay in effect
        standalone, with or without this companion:
      </p>
      <div className="row wrap">
        <span className={state.midi.backendAvailable ? 'badge ok' : 'badge'}>
          {state.midi.backendAvailable
            ? `MIDI route to stock found${state.midi.stockClientName ? ` (${state.midi.stockClientName})` : ''}`
            : 'MIDI route to stock not detected'}</span>
        <span className={state.midi.ready ? 'badge ok' : 'badge'}>
          {state.midi.ready ? 'MIDI control ready' : 'MIDI control not ready'}</span>
      </div>
      <p className="muted">{state.midi.backendDetail}. Stock settings
        cannot be read back by WingmanQOL, so confirm each one here after
        setting it on the unit:</p>
      <ul className="settings-steps">
        {state.midi.requiredSettings.map((r) => (
          <li key={r.key}>
            <label className="inline">
              <input type="checkbox" checked={r.confirmed}
                onChange={(e) => setMidiSetting(r.key, e.target.checked)} />
              {' '}{r.label}
            </label>
          </li>
        ))}
      </ul>
      <p className="muted">
        Standalone note: companion Play starts the unit following MIDI
        clock from the WingmanQOL service on the unit; press Stop here
        (or in MCP) to end it. Everything else — pads, sequences, the
        settings above — is plain stock behaviour and keeps working
        without the companion.
      </p>

      <h3>MCP — control the unit from an AI client</h3>
      <p>
        WingmanQOL includes an MCP server ({MCP_TOOLS.length} tools: state,
        transport, tracks, notes, chop, tuner, sequences, song, mutes,
        metronome, automation, page sync). It runs <strong>on your
        computer</strong> and talks to the unit over the USB network link at{' '}
        <code>{unitBase}</code>. Destructive tools need <code>confirm: true</code>;
        pads/transport/sequence report <code>applied: true</code> when the
        MIDI route above is ready; other stock-facing changes report
        <code>applied: false</code> until their hooks are pinned.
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
          in mock mode the link only works once a unit is connected).</li>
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
    </section>
  );
}
