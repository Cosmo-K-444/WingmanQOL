# Pinning evidence plan — helper route (updated 13 Dec 2026)

Kramer approved adding the in-process helper 13 Dec 2026 and said
"go ahead" for measurement plus skeleton build. Install/enable on
the unit is a separate go-ahead. This build is VM-only.

## Plain-terms architecture

1. USB MIDI front door: pads, clock, sequence only. Mixer, EQ, FX,
   pages, save, stop-all are ignored there (hardware-proven).
2. Helper inside stock app pretends to be a finger: it inserts the
   same internal messages physical buttons/knobs send.
3. Helper skeleton 0.6.0: pass-through by default, fingerprint
   fail-closed, watchdog releases synthetic presses, synthetic B2
   only behind flag plus measured ID, double-stop and device
   sequence flash interfaces stubbed honestly (applied: false).
4. Supervisor does NOT preload the helper in this build. Every
   helper flag ships off.

## Already pinned (applied: true via stock MIDI)

1. Pads: channel 1, notes 36-51 (PAD n = 35 + n), velocity kept.
2. Transport: MIDI Start / clock / Stop (Sync In: MIDI Clock).
3. Sequence select: Program Change (Receive Program Change:
   Sequence), verified on hardware.
4. Stop-all downgraded 0.6.0: MIDI Stop sent, but CC120/CC123/
   note-offs do not silence long samples (Kramer hardware test
   13 Dec 2026). True double-press Stop needs helper injection.

## Measurement session (next, with Kramer at unit)

1. Throwaway project, samples loaded, one control at a time.
2. Log internal surface messages for: B1, B2, B3, SHIFT, PAD FX,
   KNOB FX, SEQ, SAMPLE, MUTE, STOP, PLAY, encoder turn/push,
   K1, K2, K3, MAIN VOLUME, FADER, PAD BANK, TAP TEMPO, ERASE.
3. Known from open-source scan, to confirm not assume: buttons
   channel 1 notes, pads channel 10, encoder CC100 relative,
   K1 CC16, MAIN VOLUME CC19, encoder push note 111, SAMPLE 6,
   SEQ 7. B1-B3, SHIFT, PAD FX, KNOB FX, K2, K3 IDs unknown.
4. Double STOP timing matrix: long one-shot, gaps 150/300/500/
   800 ms, playing and stopped, FX tail check.
5. SHIFT timing: SHIFT down, button down/up, SHIFT up, stuck-key
   check after each, safe combos first (SHIFT+SEQ, SHIFT+SAMPLE).
6. External MIDI CC emission capture same session (knobs per page).

## Targets after measurement, in order

1. Helper pass-through on unit: stock behaves stock, physical
   controls always win, watchdog release proven.
2. Synthetic B2 single control, throwaway, Kramer confirms.
3. Double-stop surface synthesis, long sample silence confirmed.
4. Device sequence flash "Sequence: [name]" via display takeover,
   audio dropout check, screen release cleanliness.
5. Remote Screen mirror pixels (protocol documented in MIT
   SampleScope; password transient, never stored).
6. Page dispatch, SHIFT combos, knob page-focus control, mute.
7. Metronome in-process click, monitor-only, count-in.
8. Save/load gesture sequences screen-verified, never blind.
9. Phase 4 mixer/EQ/FX: page-focus knob control first; direct
   parameter addressing still unproven.

## Rules

1. Throwaway project only; no writes to real projects.
2. No guessed IDs or dispatch; fail-closed stays.
3. Each claimed pin needs hardware evidence plus Kramer's
   visual/audible confirmation before applied: true.
4. Standalone principle: helper lives on unit, companion only
   configures; flag exceptions.
5. Physical escape: helper never blocks physical controls, never
   leaves SHIFT/button stuck, releases on companion disconnect.
