let ctx: AudioContext | null = null;
import { downloadFileBytes } from './api';
function ac(): AudioContext { ctx ??= new AudioContext(); if (ctx.state === 'suspended') void ctx.resume(); return ctx; }
function kick(vol: number) { const a = ac(), o = a.createOscillator(), g = a.createGain(); o.frequency.setValueAtTime(150, a.currentTime); o.frequency.exponentialRampToValueAtTime(45, a.currentTime + 0.12); g.gain.setValueAtTime(vol, a.currentTime); g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + 0.18); o.connect(g).connect(a.destination); o.start(); o.stop(a.currentTime + 0.2); }
function noise(vol: number, dur: number, freq: number) { const a = ac(), len = Math.floor(a.sampleRate * dur), buf = a.createBuffer(1, len, a.sampleRate), d = buf.getChannelData(0); for (let i = 0; i < len; i++) d[i] = (Math.random() * 2 - 1) * (1 - i / len); const src = a.createBufferSource(); src.buffer = buf; const f = a.createBiquadFilter(); f.type = 'bandpass'; f.frequency.value = freq; const g = a.createGain(); g.gain.value = vol; src.connect(f).connect(g).connect(a.destination); src.start(); }
export function metronomeClick(beatInBar: number, volume: number) { if (beatInBar % 2 === 0) kick(volume * 0.8); else noise(volume * 0.7, 0.14, 2000); }

/** Short pitched tone preview for a MIDI pitch (pencil edits, tuner). */
export function previewPitch(midi: number, volume = 0.5) {
  const a = ac(), o = a.createOscillator(), g = a.createGain();
  o.type = 'triangle';
  o.frequency.value = 440 * Math.pow(2, (midi - 69) / 12);
  g.gain.setValueAtTime(Math.max(0.01, Math.min(1, volume)) * 0.5, a.currentTime);
  g.gain.exponentialRampToValueAtTime(0.001, a.currentTime + 0.3);
  o.connect(g).connect(a.destination);
  o.start(); o.stop(a.currentTime + 0.35);
}

/**
 * 0.3.34 item 28 real sample audition: fetch the sample from the
 * unit, decode it, play the segment. Returns an error message on
 * failure, null on success. Replaces the old placeholder tones.
 */
const auditionCache = new Map<string, AudioBuffer>();
export async function auditionSample(base: string, path: string,
    startSec = 0, endSec = 0, volume = 0.8): Promise<string | null> {
  try {
    let buf = auditionCache.get(path);
    if (!buf) {
      const bytes = await downloadFileBytes(base, path);
      const a = ac();
      buf = await a.decodeAudioData(bytes);
      auditionCache.set(path, buf);
      if (auditionCache.size > 8) {
        const oldest = auditionCache.keys().next().value;
        if (oldest !== undefined) auditionCache.delete(oldest);
      }
    }
    const a = ac();
    const dur = endSec > startSec ? endSec - startSec : buf.duration - startSec;
    if (dur <= 0) return 'Sample audition failed: slice length is zero.';
    const src = a.createBufferSource();
    src.buffer = buf;
    const g = a.createGain();
    g.gain.value = Math.max(0.01, Math.min(1, volume)) * 0.8;
    src.connect(g).connect(a.destination);
    src.start(0, startSec, dur);
    return null;
  } catch (e) {
    return e instanceof Error ? e.message : 'Sample fetch failed.';
  }
}

/** F19 schedule preview in the browser: count-in bars
 * first, then playback bars; kick on odd beats, snare on even.
 * Returns a cancel function. This is browser audio only — on the
 * unit the click is monitor-only and stays out of recordings. */
export function previewMetronomeSchedule(
  bpm: number, bars: number, countInBars: number, volume: number,
): () => void {
  const timers: number[] = [];
  const secPerBeat = 60 / Math.max(20, Math.min(300, bpm));
  const totalBeats = (countInBars + bars) * 4;
  for (let beat = 0; beat < totalBeats; beat++) {
    const beatInBar = beat % 4;
    timers.push(window.setTimeout(
      () => metronomeClick(beatInBar, volume), beat * secPerBeat * 1000));
  }
  return () => timers.forEach((t) => window.clearTimeout(t));
}

/** Browser audio (0.3.17): MPC Sample USB audio input -> browser ->
 *  chosen output (e.g. Scarlett). Convenience monitoring only;
 *  latency is tens of ms, Audinaut stays the playing route.
 *
 *  Hardware evidence driving this shape: HTTPS permission prompt
 *  works, MPC Sample can be selected, Audinaut not running, yet
 *  start failed with a generic "Could not start audio source".
 *  The old code first started the browser default input (which
 *  was the Scarlett 2i2 microphone), then restarted with an exact
 *  deviceId plus a rigid channelCount:2 constraint. This version
 *  never connects a non-MPC input to the output: a permission
 *  probe stream is stopped immediately and never played, the MPC
 *  Sample input is auto-selected by label (remembered choice
 *  first), and a constraint fallback ladder relaxes channel
 *  count, sample rate and device exactness step by step. Every
 *  failed attempt reports its exact error name and message, and
 *  Browser output is claimed only after a verified MPC track is
 *  actually playing. */
const MPC_LABEL = /mpc/i;
const NON_MPC_LABEL = /scarlett|focusrite/i;
const REMEMBER_ID = 'wingman-browser-audio-device-id';
const REMEMBER_LABEL = 'wingman-browser-audio-device-label';

function isMpcInput(d: { label: string }): boolean {
  return MPC_LABEL.test(d.label) && !NON_MPC_LABEL.test(d.label);
}
function errorText(e: unknown): string {
  if (e instanceof DOMException) return `${e.name}: ${e.message}`;
  if (e instanceof Error) return `${e.name}: ${e.message}`;
  return String(e);
}
function rememberInput(d: MediaDeviceInfo) {
  try {
    window.localStorage.setItem(REMEMBER_ID, d.deviceId);
    window.localStorage.setItem(REMEMBER_LABEL, d.label);
  } catch { /* companion-only preference */ }
}
function rememberedInput(inputs: MediaDeviceInfo[]): MediaDeviceInfo | null {
  try {
    const id = window.localStorage.getItem(REMEMBER_ID);
    const label = window.localStorage.getItem(REMEMBER_LABEL);
    const byId = inputs.find((d) => id && d.deviceId === id && isMpcInput(d));
    if (byId) return byId;
    const byLabel = inputs.find((d) => label && d.label === label && isMpcInput(d));
    if (byLabel) return byLabel;
  } catch { /* fall through to label match */ }
  return null;
}

export class BrowserMonitor {
  private stream: MediaStream | null = null;
  private ctx: AudioContext | null = null;
  private gain: GainNode | null = null;
  selectedLabel = '';

  /** Constraint ladder for one chosen MPC input. Each step keeps
   *  echo cancellation, noise suppression and auto gain off where
   *  the browser accepts them, then relaxes: exact device with
   *  ideal stereo + 44.1 kHz, exact device ideal stereo, exact
   *  device plain, ideal device, and finally plain audio:true
   *  which is accepted only if the opened track really is the
   *  MPC Sample (never a Scarlett microphone). */
  private ladder(device: MediaDeviceInfo):
      Array<{ name: string; audio: MediaTrackConstraints | boolean }> {
    const base: MediaTrackConstraints = {
      echoCancellation: false, noiseSuppression: false,
      autoGainControl: false,
    };
    const exact = { exact: device.deviceId };
    return [
      { name: 'exact MPC, ideal 2 channels, ideal 44100 Hz',
        audio: { ...base, deviceId: exact,
          channelCount: { ideal: 2 }, sampleRate: { ideal: 44100 } } },
      { name: 'exact MPC, ideal 2 channels',
        audio: { ...base, deviceId: exact, channelCount: { ideal: 2 } } },
      { name: 'exact MPC, no channel/sample-rate constraint',
        audio: { ...base, deviceId: exact } },
      { name: 'exact MPC only', audio: { deviceId: exact } },
      { name: 'preferred MPC (not exact)',
        audio: { ...base, deviceId: { ideal: device.deviceId } } },
      { name: 'plain audio, verified MPC track only', audio: true },
    ];
  }

  async start(device: MediaDeviceInfo, volume: number): Promise<string> {
    this.stop();
    this.selectedLabel = device.label || '(unlabelled MPC input)';
    const failures: string[] = [];
    let stream: MediaStream | null = null;
    let usedStep = '';
    for (const step of this.ladder(device)) {
      try {
        const candidate = await navigator.mediaDevices.getUserMedia(
          { audio: step.audio });
        const track = candidate.getAudioTracks()[0];
        const trackLabel = track?.label ?? '';
        if (trackLabel && !isMpcInput({ label: trackLabel })) {
          candidate.getTracks().forEach((t) => t.stop());
          failures.push(`${step.name} -> opened non-MPC input ` +
            `"${trackLabel}", refused`);
          continue;
        }
        stream = candidate;
        usedStep = step.name;
        if (trackLabel) this.selectedLabel = trackLabel;
        break;
      } catch (e) {
        failures.push(`${step.name} -> ${errorText(e)}`);
      }
    }
    if (!stream) {
      const busy = failures.some((f) => /NotReadableError|AbortError/.test(f));
      throw new Error(
        `Selected input "${this.selectedLabel}" could not start` +
        (busy ? ' (device busy or unreadable — close any app ' +
          'holding the MPC Sample input, then press Use browser)' : '') +
        `. Attempts: ${failures.join(' | ')}`);
    }
    this.stream = stream;
    try {
      this.ctx = new AudioContext(
        { latencyHint: 'interactive', sampleRate: 44100 });
    } catch {
      this.ctx = new AudioContext({ latencyHint: 'interactive' });
    }
    if (this.ctx.state === 'suspended')
      await this.ctx.resume().catch(() => undefined);
    if (this.ctx.state === 'suspended') {
      this.stop();
      throw new Error('Browser permission was granted for ' +
        `"${this.selectedLabel}", but the browser paused audio ` +
        'until you tap. Press Use browser to start Browser output.');
    }
    const src = this.ctx.createMediaStreamSource(this.stream);
    this.gain = this.ctx.createGain(); this.gain.gain.value = volume;
    src.connect(this.gain).connect(this.ctx.destination);
    const settings = this.stream.getAudioTracks()[0]?.getSettings();
    const detail = settings
      ? ` Track: ${settings.channelCount ?? '?'} channel(s), ` +
        `${settings.sampleRate ?? '?'} Hz.`
      : '';
    const ms = Math.round(((this.ctx.outputLatency || 0) +
      (this.ctx.baseLatency || 0)) * 1000);
    return `Selected input "${this.selectedLabel}" started via ` +
      `${usedStep}.${detail} Reported output latency about ${ms} ms ` +
      'plus USB and capture buffering. Audinaut remains the ' +
      'low-latency playing route.';
  }
  setVolume(v: number) { if (this.gain) this.gain.gain.value = v; }
  stop() {
    this.stream?.getTracks().forEach((t) => t.stop()); this.stream = null;
    void this.ctx?.close(); this.ctx = null; this.gain = null;
  }
  get running() { return this.stream !== null; }
  get contextState() { return this.ctx?.state ?? 'closed'; }
}
export async function listAudioInputs(): Promise<MediaDeviceInfo[]> {
  const devices = await navigator.mediaDevices.enumerateDevices();
  return devices.filter((d) => d.kind === 'audioinput');
}

/** Enumerate with labels. Before permission, labels are blank, so
 *  one probe stream is opened only to unlock labels and stopped
 *  immediately — it is never connected to any output, so a
 *  Scarlett microphone default is never played or silently used. */
async function labelledInputs(): Promise<MediaDeviceInfo[]> {
  let inputs = await listAudioInputs();
  if (inputs.some((d) => d.label)) return inputs;
  const probe = await navigator.mediaDevices.getUserMedia({ audio: true });
  probe.getTracks().forEach((t) => t.stop());
  inputs = await listAudioInputs();
  return inputs;
}

export type BrowserAudioState = {
  status: 'idle'|'off'|'asking'|'granted'|'blocked'|'unavailable'|'error';
  enabled?: boolean;
  message: string;
  selectedInput?: string;
};
const REMEMBER_ENABLED='wingman-browser-output-enabled';
function rememberedEnabled(){try{return window.localStorage.getItem(REMEMBER_ENABLED)!=='0';}catch{return true;}}
let browserAudioState: BrowserAudioState = { status:'idle', enabled:true, message:'Browser output not started yet.' };
const browserAudioListeners = new Set<() => void>();
const browserMonitor = new BrowserMonitor();
let browserAudioStarted = false;
function setBrowserAudioState(next: BrowserAudioState) {
  browserAudioState = {...next, enabled: next.enabled ?? browserAudioState.enabled};
  browserAudioListeners.forEach((fn) => fn());
}
export function subscribeBrowserAudio(fn: () => void) {
  browserAudioListeners.add(fn);
  return () => { browserAudioListeners.delete(fn); };
}
export function getBrowserAudioState() { return browserAudioState; }

export function stopBrowserAudio(){browserMonitor.stop();browserAudioStarted=false;setBrowserAudioState({status:'off',enabled:false,message:'Browser output off. Browser capture and output stopped; Audinaut route is unchanged.'});return browserAudioState;}
export async function setBrowserAudioEnabled(enabled:boolean){try{window.localStorage.setItem(REMEMBER_ENABLED,enabled?'1':'0');}catch{} if(!enabled)return stopBrowserAudio(); setBrowserAudioState({...browserAudioState,enabled:true,status:'idle',message:'Browser output on. Starting selected MPC Sample input…'}); return startDefaultBrowserAudio(true);}
/** Default browser audio: ask for audio-input permission on first
 *  companion open (HTTPS secure context), auto-default to the MPC
 *  Sample input, remember it, and report the exact selected input
 *  and exact error on failure. Routing says Browser output only
 *  when a verified MPC track is playing; otherwise Use browser. */
export async function startDefaultBrowserAudio(force = false): Promise<BrowserAudioState> {
  if(!rememberedEnabled()&&!force){browserMonitor.stop();setBrowserAudioState({status:'off',enabled:false,message:'Browser output off. Turn it on in Routing to start the selected MPC Sample input.'});return browserAudioState;}
  if (browserAudioStarted && !force) return browserAudioState;
  if (browserAudioState.status === 'asking') return browserAudioState;
  browserAudioStarted = true;
  try{window.localStorage.setItem(REMEMBER_ENABLED,'1');}catch{}
  setBrowserAudioState({...browserAudioState,enabled:true});
  if (!window.isSecureContext) {
    setBrowserAudioState({ status:'blocked', message:'Browser blocked audio-input permission on this plain HTTP address, so Browser output is not active. Open the companion over HTTPS, then use the Use browser button, or keep using Audinaut.' });
    return browserAudioState;
  }
  if (!navigator.mediaDevices?.getUserMedia) {
    setBrowserAudioState({ status:'unavailable', message:'This browser does not offer audio-input capture here, so Browser output is not active. Keep using Audinaut.' });
    return browserAudioState;
  }
  setBrowserAudioState({ status:'asking', message:'Asking the browser for audio-input permission…' });
  try {
    const inputs = await labelledInputs();
    const mpc = rememberedInput(inputs) ?? inputs.find(isMpcInput) ?? null;
    if (!mpc) {
      browserMonitor.stop();
      const seen = inputs.map((d) => d.label || '(unlabelled)').join(', ');
      setBrowserAudioState({ status:'unavailable',
        message:'Browser permission was granted, but no MPC Sample ' +
          'audio input was found, so Browser output is not active. ' +
          `Inputs seen: ${seen || 'none'}. A Scarlett microphone ` +
          'is never used silently.' });
      return browserAudioState;
    }
    rememberInput(mpc);
    const msg = await browserMonitor.start(mpc, 0.8);
    setBrowserAudioState({ status:'granted',
      selectedInput: browserMonitor.selectedLabel,
      message:`Browser output. ${msg}` });
  } catch (e) {
    browserMonitor.stop();
    const name = e instanceof DOMException ? e.name : '';
    setBrowserAudioState({
      status: name === 'NotAllowedError' ? 'blocked' : 'error',
      selectedInput: browserMonitor.selectedLabel || undefined,
      message: name === 'NotAllowedError'
        ? `Browser permission was not granted (${errorText(e)}), so Browser output is not active. Press Use browser to ask again.`
        : name === 'NotFoundError'
          ? `No audio input was found (${errorText(e)}), so Browser output is not active.`
          : `Browser output could not start: ${errorText(e)}`,
    });
  }
  return browserAudioState;
}

/** Decode browser-supported audio (FLAC/MP3/WAV/OGG) via WebAudio and
 * encode as 16-bit PCM WAV for ProjectData upload + waveform preview. */
export async function decodeAndEncodeWav(rawBytes: ArrayBuffer): Promise<{
  wavBytes: Uint8Array;
  sampleRate: number;
  channels: number;
  durationSec: number;
  peaks: number[];
}> {
  const Ctx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
  const ctx = new Ctx();
  try {
    const decoded = await ctx.decodeAudioData(rawBytes.slice(0));
    const channels = Math.min(2, decoded.numberOfChannels);
    const frames = decoded.length;
    const sampleRate = decoded.sampleRate;
    const totalSamples = frames * channels;
    const byteLen = 44 + totalSamples * 2;
    const buf = new ArrayBuffer(byteLen);
    const view = new DataView(buf);
    const writeStr = (off: number, s: string) => { for (let i = 0; i < s.length; i++) view.setUint8(off + i, s.charCodeAt(i)); };
    writeStr(0, 'RIFF'); view.setUint32(4, 36 + totalSamples * 2, true);
    writeStr(8, 'WAVE'); writeStr(12, 'fmt '); view.setUint32(16, 16, true);
    view.setUint16(20, 1, true); view.setUint16(22, channels, true);
    view.setUint32(24, sampleRate, true); view.setUint32(28, sampleRate * channels * 2, true);
    view.setUint16(32, channels * 2, true); view.setUint16(34, 16, true);
    writeStr(36, 'data'); view.setUint32(40, totalSamples * 2, true);
    const chData = Array.from({ length: channels }, (_, c) => decoded.getChannelData(c));
    let outIdx = 44;
    for (let i = 0; i < frames; i++) {
      for (let c = 0; c < channels; c++) {
        const clamped = Math.max(-1, Math.min(1, chData[c][i]));
        view.setInt16(outIdx, Math.round(clamped * 32767), true);
        outIdx += 2;
      }
    }
    const peaks: number[] = [];
    const mono = chData[0];
    const bins = 64;
    for (let b = 0; b < bins; b++) {
      const s0 = Math.floor((b * frames) / bins);
      const s1 = Math.max(s0 + 1, Math.floor(((b + 1) * frames) / bins));
      let pk = 0;
      for (let i = s0; i < s1 && i < frames; i++) pk = Math.max(pk, Math.abs(mono[i]));
      peaks.push(pk);
    }
    return { wavBytes: new Uint8Array(buf), sampleRate, channels, durationSec: decoded.duration, peaks };
  } finally {
    await ctx.close().catch(() => undefined);
  }
}
