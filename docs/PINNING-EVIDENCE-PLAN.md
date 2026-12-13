# Pinning evidence plan — guided session (deferred)

Prepared 13 Dec 2026. No unit/PC contact in the prep build; the
guided session runs only with Kramer at the unit, throwaway
project, one variable at a time, observation before any write.

## Already pinned (applied: true via stock MIDI)

1. Pads: channel 1, notes 36–51 (PAD n = 35 + n), velocity kept.
2. Transport: MIDI Start / clock / Stop (Sync In: MIDI Clock).
3. Sequence select: Program Change (Receive Program Change:
   Sequence), verified on hardware.
4. Stop-all (0.5.0): Stop + CC120/CC123 + pad note-offs,
   mirroring device double-press Stop. Needs hardware confirm.

## Targets, in order

1. Remote Screen protocol: identify what the unit webserver
   speaks, whether the official remote screen yields pixels
   plus input injection. Success = mirror frame + B1–B3/K1–K3/
   encoder/page dispatch through a stock route.
2. MIDI CC audit: capture stock MIDI out while turning K1–K3
   and encoder on each page; then single CC sends back in on a
   throwaway project, watching for parameter response.
   Success = parameter dispatch map for Phase 4 mixer/EQ/FX.
3. SHIFT combo audit: list every SHIFT+button / SHIFT+pad
   stock function from the manual and unit, mirror exactly in
   companion; MIDI-reachable combos applied: true, rest
   applied: false until dispatch pins.
4. Display-activity detector: correlate display interrupt
   bursts with page changes to confirm unit page for sync.
5. Save detection: filesystem signature already observed;
   triggering save stays unpinned unless a stock route appears.
6. Sequence flash on device ("Sequence: [name]"): companion
   flash ships in 0.5.0 as interim, flagged companion-only;
   device flash needs target 1.

## Rules

1. Throwaway project only; no writes to real projects.
2. No guessed addresses or dispatch; fail-closed stays.
3. Each claimed pin needs hardware evidence plus Kramer's
   visual/audible confirmation before applied: true.
4. Standalone principle: pinned routes must be stock
   behaviour usable without the companion; flag exceptions.
