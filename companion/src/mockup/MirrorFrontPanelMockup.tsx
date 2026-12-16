import { create } from 'zustand';
import './mirror-front-panel-mockup.css';

type MockupState = {
  shiftLocked: boolean;
  bank: string;
  lastPressed: string;
  toggleShiftLock: () => void;
  cycleBank: () => void;
  press: (label: string) => void;
};

const useMockupStore = create<MockupState>((set) => ({
  shiftLocked: false,
  bank: 'A',
  lastPressed: 'Nothing pressed in this mockup yet.',
  toggleShiftLock: () =>
    set((state) => ({
      shiftLocked: !state.shiftLocked,
      lastPressed: state.shiftLocked
        ? 'SHIFT lock released in mockup only.'
        : 'SHIFT locked in mockup only. Buttons keep original labels and use a lighter shade.',
    })),
  cycleBank: () =>
    set((state) => {
      const banks = ['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'];
      const next = banks[(banks.indexOf(state.bank) + 1) % banks.length];
      return {
        bank: next,
        lastPressed: `Bank ${next} shown in mockup only. Real bank control is not claimed working.`,
      };
    }),
  press: (label) => set({ lastPressed: `${label} pressed in mockup only. No unit command was sent.` }),
}));

type PanelButtonProps = {
  label: string;
  subLabel?: string;
  tone?: 'dark' | 'blue' | 'orange' | 'record' | 'stop' | 'play';
  measured?: boolean;
  wide?: boolean;
  onPress?: () => void;
};

function PanelButton({ label, subLabel, tone = 'dark', measured = false, wide = false, onPress }: PanelButtonProps) {
  const press = useMockupStore((state) => state.press);
  const shiftLocked = useMockupStore((state) => state.shiftLocked);
  return (
    <div className={`mock-button-wrap ${wide ? 'wide' : ''}`}>
      <button
        type="button"
        className={`mock-button tone-${tone} ${shiftLocked ? 'shift-locked' : ''} ${measured ? '' : 'visual-only'}`}
        title={measured ? 'Measured control in WingmanQOL; mockup sends no command.' : 'Visual only in this mockup; not measured or claimed working.'}
        onClick={() => (onPress ? onPress() : press(label.replace(/\n/g, ' ')))}
      >
        {label.split('\n').map((line) => (
          <span key={line}>{line}</span>
        ))}
      </button>
      {subLabel ? <div className="mock-sub-label">{subLabel}</div> : null}
    </div>
  );
}

function Knob({ label, measured = false, large = false, decorative = false, hideLabel = false }: { label: string; measured?: boolean; large?: boolean; decorative?: boolean; hideLabel?: boolean }) {
  const press = useMockupStore((state) => state.press);
  if (decorative) {
    return (
      <div className="mock-knob-wrap" aria-hidden="true">
        <div className={`mock-knob decorative ${large ? 'large' : ''}`}>
          <span className="mock-knob-pointer" />
        </div>
        {hideLabel ? null : <div className="mock-knob-label">{label}</div>}
      </div>
    );
  }
  return (
    <div className="mock-knob-wrap">
      <button
        type="button"
        className={`mock-knob ${large ? 'large' : ''} ${measured ? '' : 'visual-only'}`}
        title={measured ? 'Measured control in WingmanQOL; mockup sends no command.' : 'Visual only in this mockup; not measured or claimed working.'}
        onClick={() => press(label)}
        aria-label={label}
      >
        <span className="mock-knob-pointer" />
      </button>
      {hideLabel ? null : <div className="mock-knob-label">{label}</div>}
    </div>
  );
}

const pads = [
  [13, 'TRIM SAMPLE'], [14, 'TIME CORRECT'], [15, 'WARP'], [16, 'PROJECT'],
  [9, 'FADER'], [10, 'REC QUANTIZE'], [11, 'RESAMPLE'], [12, 'SONG'],
  [5, 'COMPRESSOR'], [6, 'HALF SPEED'], [7, 'DOUBLE SPEED'], [8, 'MIDI CONFIG'],
  [1, 'FULL LEVEL'], [2, 'HALF SEQ'], [3, 'DOUBLE SEQ'], [4, 'COUNT-IN'],
] as const;

export default function MirrorFrontPanelMockup() {
  const shiftLocked = useMockupStore((state) => state.shiftLocked);
  const toggleShiftLock = useMockupStore((state) => state.toggleShiftLock);
  const press = useMockupStore((state) => state.press);
  const lastPressed = useMockupStore((state) => state.lastPressed);
  const bank = useMockupStore((state) => state.bank);
  const cycleBank = useMockupStore((state) => state.cycleBank);

  return (
    <main className="mock-page">
      <header className="mock-header">
        <div>
          <h1>WingmanQOL Mirror front-panel mockup</h1>
          <p>Mockup only. No unit command is sent. Measured identities wired in real Mirror; mockup sends no command.</p>
        </div>
        <div className="mock-status" aria-live="polite">{lastPressed}</div>
      </header>

      <section className="mock-device" aria-label="MPC Sample front panel mockup">
        <div className="mock-top-strip">
          <div className="mock-brand">
            <div className="mock-akai">AKAI</div>
            <div className="mock-professional">professional</div>
            <div className="mock-main-volume">
              <Knob label="MAIN VOLUME" measured decorative />
            </div>
          </div>

          <div className="mock-bank" data-active-bank={bank} aria-label="Pad bank letters">
            {['E', 'F', 'G', 'H', 'A', 'B', 'C', 'D'].map((letter) => <span key={letter} className={bank === letter ? 'active' : ''}>{letter}</span>)}
            <div className="mock-bank-light" aria-hidden="true"
              style={{ gridColumn: (['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'].indexOf(bank) % 4) + 1 }} />
          </div>

          <div className="mock-screen-block">
            <div className="mock-b-row">
              <PanelButton label="B1" measured />
              <PanelButton label="B2" measured />
              <PanelButton label="B3" measured />
            </div>
            <div className="mock-screen" aria-label="Mock MPC screen">
              <div className="mock-screen-tabs"><span className="selected">Trim</span><span>Tune</span><span>Filter</span></div>
              <div className="mock-screen-title">A01&nbsp;&nbsp;L.Dre - Fav Kick 3001</div>
              <svg className="mock-wave" viewBox="0 0 320 92" role="img" aria-label="Mock waveform">
                <path d="M4 24 L18 8 L28 42 L40 14 L52 38 L66 20 L82 28 L320 28" />
                <path d="M4 68 L18 52 L28 84 L40 58 L52 80 L66 64 L82 70 L320 70" />
              </svg>
              <div className="mock-screen-bottom"><span>Start</span><span>End</span><span>Loop</span></div>
            </div>
          </div>

          <div className="mock-speaker-block">
            <div className="mock-model">MPC SAMPLE</div>
            <div className="mock-speaker" aria-hidden="true" />
          </div>
        </div>

        <div className="mock-body">
          <aside className="mock-left">
            <div className="mock-section-title"><span />MODE<span /></div>
            <div className="mock-two-col">
              <PanelButton label="SAMPLE" subLabel="INPUT CONFIG" measured />
              <PanelButton label="SEQ" subLabel="STEP EDIT" measured />
              <PanelButton label={'PAD\nFX'} subLabel="FLEX BEAT" tone="orange" measured />
              <PanelButton label={'KNOB\nFX'} subLabel="FX SELECT" tone="orange" measured />
            </div>
            <div className="mock-divider" />
            <div className="mock-two-col mock-shift-row">
              <div className="mock-button-wrap">
                <div className={`mock-shift-combined ${shiftLocked ? 'locked' : ''}`}>
                  <button type="button" className="mock-shift-lock" onClick={toggleShiftLock} aria-label="Toggle SHIFT lock in mockup">
                    {shiftLocked ? '🔒' : '🔓'}
                  </button>
                  <button type="button" className="mock-shift-main" onClick={() => press('SHIFT')} aria-label="SHIFT" />
                </div>
                <div className="mock-sub-label">SHIFT</div>
              </div>
              <PanelButton label={'PAD\nBANK'} onPress={cycleBank} />
            </div>

            <div className="mock-fader-block">
              <button type="button" className="mock-fader" onClick={() => press('FADER')} aria-label="Fader">
                <span className="mock-fader-cap" />
              </button>
              <span className="mock-fader-light" />
            </div>

            <div className="mock-two-col mock-bottom-left">
              <PanelButton label="ERASE" subLabel="COPY" measured />
              <PanelButton label={'NOTE\nREPEAT'} subLabel="TRIPLET" measured />
            </div>
          </aside>

          <section className="mock-centre">
            <div className="mock-k-row">
              <Knob label="K1" measured large />
              <Knob label="K2" measured large />
              <Knob label="K3" measured large />
            </div>
            <div className="mock-pad-grid">
              {pads.map(([number, label]) => (
                <div className="mock-pad-wrap" key={number}>
                  <button
                    type="button"
                    className={`mock-pad ${number === 1 ? 'selected' : ''} ${shiftLocked ? 'shift-locked' : ''}`}
                    onClick={() => press(`PAD ${number}`)}
                    aria-label={`Pad ${number}, ${label}`}
                  />
                  <div className="mock-pad-label"><span>{number}</span><strong>{label}</strong></div>
                </div>
              ))}
            </div>
          </section>

          <aside className="mock-right">
            <div className="mock-section-title"><span />PAD PLAY<span /></div>
            <div className="mock-two-col">
              <PanelButton label="CHOP" subLabel="NOTE ON" tone="blue" measured />
              <PanelButton label="MUTE" subLabel="UNMUTE ALL" tone="blue" measured />
              <PanelButton label="LOOP" subLabel="REVERSE" tone="blue" measured />
              <PanelButton label={'16\nLEVELS'} subLabel="TYPE" tone="blue" measured />
            </div>
            <div className="mock-divider" />
            <div className="mock-two-col">
              <PanelButton label={'SAMPLE\nSELECT'} subLabel="SAVE SAMPLE" measured />
              <PanelButton label={'TAP\nTEMPO'} subLabel="METRO" measured />
            </div>

            <div className="mock-encoder-block">
              <div className="mock-mic" aria-hidden="true">🎙</div>
              <Knob label="Encoder" measured large hideLabel />
            </div>

            <div className="mock-two-col">
              <PanelButton label="−" subLabel="UNDO" measured />
              <PanelButton label="+" subLabel="REDO" measured />
              <PanelButton label={'SAMPLE\nRECORD'} subLabel="RECALL" tone="record" measured />
              <PanelButton label={'SEQ\nRECORD'} subLabel="RECALL" tone="record" measured />
              <PanelButton label="■" tone="stop" measured />
              <PanelButton label="▶" subLabel="CONTINUE" tone="play" measured />
            </div>
          </aside>
        </div>

        <div className="mock-wrist-rest" aria-hidden="true" />
      </section>

      <footer className="mock-notes">
        <p><strong>Measured controls drawn as functional in the real Mirror:</strong> B1, B2, B3, K1, K2, K3, MAIN VOLUME CC19, encoder, fader, pads, SAMPLE, SEQ, SHIFT, PAD FX, KNOB FX, MUTE, STOP, PLAY, MINUS, PLUS, CHOP, LOOP, 16 LEVELS, SAMPLE SELECT, NOTE REPEAT, TAP TEMPO, ERASE, SAMPLE RECORD, SEQ RECORD.</p>
        <p><strong>Remaining capture:</strong> REC GAIN unknown-CC, SHIFT+button functions, LED TX mapping, popup/mode/overlay proof, synthetic proof of new buttons.</p>
      </footer>
    </main>
  );
}
