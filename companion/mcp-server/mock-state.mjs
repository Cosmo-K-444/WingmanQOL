// In-memory mock unit. Used when MOCK=1 (the default with no UNIT_URL).
const trackNames = ['Kick','Snare','Hats','Perc','Bass','Keys','Chords','Sample','Vox Chop','FX','Strings','Lead','Sub','Claps','Ride','Master Bus'];
const padNames = ['Kick','Snare','Closed Hat','Open Hat','Clap','Rim','Low Tom','Hi Tom','Crash','Ride','Shaker','Conga','Cowbell','Chop 1','Chop 2','Chop 3'];

export function createMock() {
  const state = {
    unit: { firmware: '1.4.0.8 (mock)', modVersion: '0.1.0-phase1', connected: true },
    transport: { playing: false, bpm: 92, sequence: 1 },
    tracks: trackNames.map((name, i) => ({ id: i + 1, name, volume: 0.7, pan: 0, mute: false, solo: false })),
    pads: padNames.map((name, i) => ({ id: i + 1, name, volume: 0.8 })),
    metronome: { on: true, volume: 0.6, countInBars: 1 },
    routing: { direction: 'mpc_to_pc', buffer: 128, preset: 'MPC → Scarlett', helperPresent: false },
    jobs: [],
  };
  return {
    state,
    project: { name: 'Midnight Loop', path: '/Projects/Midnight Loop.wmqol', dirty: false },
    sequences: [1, 2, 3, 4].map((n) => ({ id: n, name: `Sequence ${n}`, bars: n === 2 ? 8 : 4 })),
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
