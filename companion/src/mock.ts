import type { FileNode, UnitState } from './types';
const trackNames = ['Kick','Snare','Hats','Perc','Bass','Keys','Chords','Sample','Vox Chop','FX','Strings','Lead','Sub','Claps','Ride','Master Bus'];
const padNames = ['Kick','Snare','Closed Hat','Open Hat','Clap','Rim','Low Tom','Hi Tom','Crash','Ride','Shaker','Conga','Cowbell','Chop 1','Chop 2','Chop 3'];
export function mockState(): UnitState {
  return {
    unit: { firmware: '1.4.0.8 (mock)', modVersion: '0.1.0-phase1', connected: false },
    transport: { playing: false, bpm: 92, sequence: 1 },
    tracks: trackNames.map((name, i) => ({ id: i + 1, name, volume: 0.55 + ((i * 7) % 35) / 100, pan: ((i % 5) - 2) / 5, mute: false, solo: false })),
    pads: padNames.map((name, i) => ({ id: i + 1, name, volume: 0.8 })),
    metronome: { on: true, volume: 0.6, countInBars: 1 },
    routing: { direction: 'mpc_to_pc', buffer: 128, preset: 'MPC → Scarlett', helperPresent: false },
    jobs: [],
  };
}
export const mockFiles: FileNode[] = [
  { name: 'Projects', path: '/Projects', kind: 'folder', children: [
    { name: 'Midnight Loop.wmqol', path: '/Projects/Midnight Loop.wmqol', kind: 'file', size: 18432 },
    { name: 'Boom Bap Sketch.wmqol', path: '/Projects/Boom Bap Sketch.wmqol', kind: 'file', size: 12288 } ] },
  { name: 'Samples', path: '/Samples', kind: 'folder', children: [
    { name: 'Drums', path: '/Samples/Drums', kind: 'folder', children: [
      { name: 'kick-dusty.wav', path: '/Samples/Drums/kick-dusty.wav', kind: 'file', size: 204800 },
      { name: 'snare-room.wav', path: '/Samples/Drums/snare-room.wav', kind: 'file', size: 163840 } ] },
    { name: 'Loops', path: '/Samples/Loops', kind: 'folder', children: [
      { name: 'soul-loop-92.wav', path: '/Samples/Loops/soul-loop-92.wav', kind: 'file', size: 2097152 } ] } ] },
  { name: 'Exports', path: '/Exports', kind: 'folder', children: [] },
];
export const sequences = [1,2,3,4].map((n) => ({ id: n, name: `Sequence ${n}`, bars: n === 2 ? 8 : 4 }));
