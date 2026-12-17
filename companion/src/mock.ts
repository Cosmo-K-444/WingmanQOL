import { PAD_PITCH, defaultMidi, defaultQuantize, defaultSequences, defaultSong, defaultSurface, defaultTrackView, type ChopSlice, type FileNode, type Note, type PadSample, type UnitState } from './types';

const trackNames = ['Kick', 'Snare', 'Hats', 'Perc', 'Bass', 'Keys', 'Chords', 'Sample', 'Vox Chop', 'FX', 'Strings', 'Lead', 'Sub', 'Claps', 'Ride', 'Master Bus'];
const padNames = ['Kick', 'Snare', 'Closed Hat', 'Open Hat', 'Clap', 'Rim', 'Low Tom', 'Hi Tom', 'Crash', 'Ride', 'Shaker', 'Conga', 'Cowbell', 'Chop 1', 'Chop 2', 'Chop 3'];
const sampleNames = ['kick-dusty.wav', 'snare-room.wav', 'hat-closed.wav', 'hat-open.wav', 'clap-tape.wav', 'rim-wood.wav', 'tom-low.wav', 'tom-hi.wav', 'crash-vinyl.wav', 'ride-dusty.wav', 'shaker.wav', 'conga.wav', 'cowbell.wav', 'soul-loop-92.wav', 'soul-loop-92.wav', 'soul-loop-92.wav'];

let noteSeq = 0;
function note(pad: number, step: number, pitch = PAD_PITCH[pad - 1], velocity = 0.85, lengthSteps = 1): Note {
  noteSeq += 1;
  return { id: `mock-n${noteSeq}`, pad, step, pitch, velocity, lengthSteps,
    startTick: step * 24, lengthTicks: lengthSteps * 24, fadeInTicks: 0, fadeOutTicks: 0,
    probability: 1 };
}
const every = (pad: number, steps: number[], velocity = 0.85) => steps.map((s) => note(pad, s, PAD_PITCH[pad - 1], velocity));
const bars4 = (pattern: number[]) => [0, 1, 2, 3].flatMap((b) => pattern.map((s) => s + b * 16));

/** Deterministic mock patterns so every Phase 2 panel has real-looking data. */
function mockNotes(trackId: number): Note[] {
  switch (trackId) {
    case 1: return every(1, bars4([0, 7, 8, 10]), 0.95); // Kick
    case 2: return [...every(2, bars4([4, 12]), 0.9), note(5, 60, PAD_PITCH[4], 0.7)]; // Snare + clap fill
    case 3: return every(3, bars4([0, 2, 4, 6, 8, 10, 12, 14]), 0.55).concat(every(4, [30, 62], 0.6)); // Hats
    case 4: return [...every(11, bars4([2, 6, 10, 14]), 0.5), ...every(12, bars4([3, 11]), 0.6)]; // Perc
    case 5: return [0, 3, 6, 10, 16, 19, 22, 26, 32, 35, 38, 42, 48, 51, 54, 58]
      .map((s, i) => note(14, s, [33, 33, 36, 38][i % 4], 0.9, 2)); // Bass (A minor)
    case 6: return [0, 8, 16, 24, 32, 40, 48, 56]
      .map((s, i) => note(15, s, [57, 60, 64, 67][i % 4], 0.7, 4)); // Keys
    case 7: return [0, 16, 32, 48].flatMap((s, i) =>
      [57, 60, 64].map((p) => note(16, s + (i === 3 ? 2 : 0), p + (i === 2 ? -2 : 0), 0.6, 12))); // Chords
    case 8: return every(14, [0, 16, 32, 48], 0.9).concat(every(15, [8, 24, 40, 56], 0.85)); // Sample chops
    case 9: return every(16, [6, 22, 38, 54], 0.75); // Vox Chop
    case 14: return every(5, bars4([4, 12]), 0.5); // Claps
    case 15: return every(10, bars4([0, 4, 8, 12]), 0.45); // Ride
    default: return [];
  }
}

function mockSample(padId: number): PadSample {
  const isLoop = padId >= 14;
  const sample: PadSample = {
    name: sampleNames[padId - 1],
    path: isLoop ? `/Samples/Loops/${sampleNames[padId - 1]}` : `/Samples/Drums/${sampleNames[padId - 1]}`,
    durationSec: isLoop ? 10.43 : 0.4 + (padId % 5) * 0.35,
    trimStart: isLoop ? (padId - 14) * 0.25 : 0.02,
    trimEnd: isLoop ? (padId - 13) * 0.25 : 0.92,
    loop: isLoop,
    reverse: padId === 9,
    normalize: padId <= 4,
    gainDb: padId === 1 ? 2 : padId === 3 ? -3 : 0,
    tuneSemitones: padId === 5 ? -1 : 0,
    tuneCents: padId === 2 ? 12 : 0,
    startSample: 0,
    endSample: 0,
    sliceIndex: isLoop ? padId - 14 : -1,
    peak: 0.9,
    rms: 0.32,
  };
  sample.startSample = Math.round(sample.trimStart * sample.durationSec * 44100);
  sample.endSample = Math.round(sample.trimEnd * sample.durationSec * 44100);
  return sample;
}

function mockSlices(): ChopSlice[] {
  const cuts = [0, 0.124, 0.251, 0.373, 0.5, 0.629, 0.748, 0.876, 1];
  return cuts.slice(0, -1).map((start, i) => ({
    id: `mock-slice-${i + 1}`,
    index: i + 1,
    name: `Slice ${i + 1}`,
    start,
    end: cuts[i + 1],
    assignedPad: i < 3 ? 14 + i : null,
    startSample: Math.round(start * 10.43 * 44100),
    endSample: Math.round(cuts[i + 1] * 10.43 * 44100),
  }));
}

export function mockState(): UnitState {
  noteSeq = 0;
  return {
    unit: { firmware: '1.4.0.8 (mock)', modVersion: '0.3.32 (mock)', connected: false },
    transport: { playing: false, bpm: 92, sequence: 1, bars: 4 },
    tracks: trackNames.map((name, i) => ({
      id: i + 1, name,
      color: ['#e74c3c', '#e67e22', '#f1c40f', '#2ecc71', '#1abc9c', '#3498db', '#9b59b6', '#e84393', '#fd79a8', '#fdcb6e', '#00b894', '#00cec9', '#0984e3', '#6c5ce7', '#d63031', '#636e72'][i],
      sample: i === 7 ? '/Samples/Loops/soul-loop-92.wav' : '',
      volume: 0.55 + ((i * 7) % 35) / 100,
      pan: ((i % 5) - 2) / 5,
      mute: false, solo: false,
      notes: mockNotes(i + 1),
      automation: i === 0
        ? [{ id: 'mock-auto-1', param: 'volume', name: 'volume', type: 'unknown', owner: 'unknown', tick: 0, value: 0.8 },
           { id: 'mock-auto-2', param: 'volume', name: 'volume', type: 'unknown', owner: 'unknown', tick: 384, value: 0.6 }]
        : [],
    })),
    pads: padNames.map((name, i) => ({ id: i + 1, name, color: '', volume: 0.8, sample: mockSample(i + 1) })),
    metronome: { on: true, volume: 0.6, countInBars: 1, global: true,
      sources: { pads: true, sequence: true, song: true },
      routing: 'monitor-only', excludeFromRecordings: true },
    companionPage: 'tracks', mpcPage: 'tracks',
    mpcMode: 'main', mpcModeId: '0x20a8', mpcOverlay: 'none',
    detectedPopup: 'none', detectedPopupId: '0x3090',
    pageSyncApplied: false,
    pageSyncReason: 'Page sync model only: MPC screen dispatch hook unpinned; not applied to unit.',
    surface: {
      ...defaultSurface(),
      leds: { 7: 127 },
      knobs: { k1: 64, k2: 64, k3: 64, cc19: -1 },
      fader: 64,
    },
    sequences: defaultSequences(), song: defaultSong(), songPlaying: false,
    songCurrent: 0, songNext: 0, songSelected: 0,
    committedPopup: 'unknown',
    trackView: defaultTrackView(), quantize: defaultQuantize(),
    routing: { direction: 'mpc_to_pc', buffer: 128, preset: 'MPC → Scarlett', helperPresent: false },
    chop: {
      sourcePad: 14,
      sourceName: 'soul-loop-92.wav',
      sourcePath: '/Samples/Loops/soul-loop-92.wav',
      sensitivity: 0.6,
      minSliceMs: 120,
      slices: mockSlices(),
      autoAssignStartPad: 14,
    },
    tuner: {
      note: 'A4', cents: 6, frequencyHz: 441.5,
      key: 'A minor', scale: 'natural minor',
      confidence: 0.72, source: 'model',
    },
    selection: { track: 1, pad: 1 },
    padBank: { letter: 'A', held: false, source: 'mock', watchdog: 'connected', disconnected: false },
    midi: defaultMidi(),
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

export const sequences = [1, 2, 3, 4].map((n) => ({ id: n, name: `Sequence ${n}`, bars: n === 2 ? 8 : 4 }));
