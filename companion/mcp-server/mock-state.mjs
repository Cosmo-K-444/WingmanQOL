// In-memory mock unit. Used when MOCK=1 (the default with no UNIT_URL).
const trackNames = ['Kick','Snare','Hats','Perc','Bass','Keys','Chords','Sample','Vox Chop','FX','Strings','Lead','Sub','Claps','Ride','Master Bus'];
const padNames = ['Kick','Snare','Closed Hat','Open Hat','Clap','Rim','Low Tom','Hi Tom','Crash','Ride','Shaker','Conga','Cowbell','Chop 1','Chop 2','Chop 3'];

export function createMock() {
  const state = {
    unit: { firmware: '1.4.0.8 (mock)', modVersion: '0.4.1-padfix-mock', connected: true },
    transport: { playing: false, bpm: 92, sequence: 1 },
    tracks: trackNames.map((name, i) => ({ id: i + 1, name, volume: 0.7, pan: 0, mute: false, solo: false })),
    pads: padNames.map((name, i) => ({ id: i + 1, name, volume: 0.8 })),
    metronome: { on: true, volume: 0.6, countInBars: 1, global: true,
      sources: { pads: true, sequence: true, song: true },
      routing: 'monitor-only', excludeFromRecordings: true,
      oddBeatSound: 'kick', evenBeatSound: 'snare' },
    companionPage: 'tracks', mpcPage: 'tracks',
    page: {
      companionPage: 'tracks', mpcPage: 'tracks', syncApplied: false,
      mpcMode: 'main', mpcModeId: '0x20a8', mpcOverlay: 'none',
      detectedPopup: 'none', detectedPopupId: '0x3090',
    },
    surface: {
      seq: 0, shiftHeld: false, selectedPad: 1,
      leds: { 7: 127 }, padColors: Array(16).fill(''),
      knobs: { k1: 64, k2: 64, k3: 64, cc19: -1 }, fader: 64,
      lastRx: { channel: -1, note: -1, velocity: 0, pressed: false },
      unmeasuredObserved: { notes: [], missingNotes: [], cc19Seen: true, complete: true },
      unknownCc: { cc: -1, value: -1, count: 0 },
    },
    song: { steps: [
        { id: 1, sequence: 1, repeats: 2, hold: false, tempoBpm: 0, mode: 'loop' },
        { id: 2, sequence: 2, repeats: 1, hold: false, tempoBpm: 0, mode: 'loop' },
      ], playing: false, current: 0, next: 0, selected: 0 },
    trackView: { track: 1, startTick: 0, endTick: 384,
      loop: { enabled: false, startTick: 0, endTick: 384 },
      fadeInTicks: 0, fadeOutTicks: 0, fadeTarget: 'volume' },
    quantize: { recQuantizeEnabled: false, gridTicks: 24, strength: 1,
      swing: 0, humanizeTicks: 6, humanizeVelocity: 8, humanizeLengthTicks: 0,
      humanizeSeed: 1, spreadMode: 'tick', spreadSemitones: 12 },
    routing: { direction: 'mpc_to_pc', buffer: 128, preset: 'MPC → Scarlett', helperPresent: false },
    midi: { backend: { backend: 'mock', available: false, stockClientFound: false,
        detail: 'mock mode; no unit MIDI route' },
      requiredSettings: [
        { key: 'midiPortUsb', label: 'MIDI Port: USB', confirmed: false },
        { key: 'padMidiIn', label: 'Pad MIDI In: On', confirmed: false },
        { key: 'midiSyncIn', label: 'MIDI Sync In: MIDI Clock', confirmed: false },
        { key: 'receiveProgramChange', label: 'Receive Program Change: Sequence', confirmed: false },
      ],
      settingsConfirmed: false, ready: false, padNoteBase: 36, padChannel: 1 },
    jobs: [],
  };
  return {
    state,
    project: { name: 'Midnight Loop', path: '/Projects/Midnight Loop.wmqol', dirty: false },
    sequences: [1, 2, 3, 4].map((n) => ({ id: n, name: `Sequence ${n}`, bars: n === 2 ? 8 : 4, mutes: {}, solos: {} })),
    parameters: { 'knob_fx.type': 'filter', 'knob_fx.amount': 0.5, 'master.volume': 0.8 },
    selection: { track: 1, pad: 1 },
    files: new Map([
      ['/Projects/Midnight Loop.wmqol', Buffer.from('mock project')],
      ['/Samples/Drums/kick-dusty.wav', Buffer.from('mock wav bytes')],
      ['/Samples/Drums/snare-room.wav', Buffer.from('mock wav bytes')],
      ['/Samples/Loops/soul-loop-92.wav', Buffer.from('mock loop bytes')],
    ]),
    lastTriggeredPad: null,
  };
}
export const clone = (v) => JSON.parse(JSON.stringify(v));
