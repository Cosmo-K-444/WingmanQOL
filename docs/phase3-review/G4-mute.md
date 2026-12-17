# Phase 3 review - G4 Mutes per sequence (persistent route, setting, solo recall, pad-mute recall, queue timing)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes, no commit.
Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY = code
exists with applied:false/mock/model-only status; UNKNOWN = no repo evidence.

Prompt scope (G4_MUTE, prompt line 74-76 and section 4): "Investigate persistent mute route,
setting read/restore, setting-off mechanism, solo/pad-mute recall, queue timing. Correct
evidence design: same pad notes in both sequences, persistent mute proven before switching,
switch, switch back. Do not use empty sequence test. Do not change setting without original
read + restore proof. Flag deviation: mute hook, Wingman mute copying, setting change."
Prompt line 168 fixes the evidence: "Persistent mute: use manual/prior proof only. Evidence
design fixed: same pad notes in both sequences, persistent mute proven red+silent before
switch, switch, switch back. If persistent route unproven, label unknown."

Note: prompt FACTS_0.3.32 contains no mute hardware facts (MUTE is not in buttons_ch1; no
TRACK MUTE STATE PER SEQUENCE setting fact). MUTE ch1 note43 and pad red/yellow lights appear
only in repo plan texts (mod/src/phase3.cpp:1125; tools/auto-confirm/harness.py:130). A claim
is not proof (lesson 30).

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| persistent route (per-sequence mute storage/recall) | MODEL-ONLY | Storage: SequenceState.mutes map (mod/include/wingman/wingman.hpp:431-436); syncCurrentSequenceUnlocked copies live mutes into the sequence entry (mod/src/phase3.cpp:383-389); loadSequenceUnlocked recalls destination mutes (phase3.cpp:390-402); set_mute stores per sequence (mod/src/state.cpp:1453-1456); set_mutes/clear_mutes/get_mutes commands (phase3.cpp:1891-1932); sidecar serialize/parse (phase3.cpp:294-297,478-489); defaults all-clear (state.cpp:255-263); recall on sidecar load (phase3.cpp:646-657) | Status item 4 "model-only", applied:false, nextProof "unit mute state recalls per sequence" (phase3.cpp:825-828); kF18Reason "stock mute dispatch hook unpinned, no hardware evidence yet; not applied to unit" (phase3.cpp:38-40); MCP mock:true applied:false (companion/mcp-server/index.mjs:711-728). No unit-side persistent route exists -> label unknown per prompt line 168. |
| setting read (TRACK MUTE STATE PER SEQUENCE) | UNKNOWN | No repo code reads this unit setting. Appears only in plan texts: confirm manual prompt "Record and restore original TRACK MUTE STATE PER SEQUENCE setting" (mod/src/phase3.cpp:864); harness knownNoRetest "TRACK MUTE STATE PER SEQUENCE setting exists, default on" (tools/auto-confirm/harness.py:132-133); "analysis: per-sequence track mute storage and setting default on" (phase3.cpp:874) | "Default on" is analysis text, not a hardware-proven prompt fact. Prompt FACTS_0.3.32 has no setting fact. Fail-closed unknown. |
| setting restore | UNKNOWN | No repo code restores any unit setting. Plan requirement only: record original setting first and restore it after (phase3.cpp:864,894; harness.py:140-143); failCriteria "original setting not restored" (phase3.cpp:864) | settings.conf in repo is mod-side config (mod/src/server.cpp:414-432; mod/src/mod_init.cpp:42-44), not the unit stock setting. Fail-closed unknown. |
| setting off mechanism | UNKNOWN | Explicit unknown claim: "Mute setting-off mechanism, solo/pad recall rule, queue-to-commit timing" (phase3.cpp:884); harness unknownClaims "Setting-off mechanism: propagation, copy on switch, or suppress recall" (harness.py:134-135); failCriteria "Setting-off propagation/copy/suppress mechanism ... missing" (phase3.cpp:864) | No propagation/copy/suppress code exists in repo. Fail-closed unknown. |
| solo recall | UNKNOWN | set_solo writes live track only, no per-sequence storage and no sync call (mod/src/state.cpp:1457-1459); SequenceState holds mutes only (wingman.hpp:431-436); solo JSON I/O exists (state.cpp:349,716,804) but no per-sequence solo map; unknownClaim "Solo and pad mute storage/recall rule" (phase3.cpp:884; harness.py:136) | No route exists -> fail-closed unknown per prompt section 4a. |
| pad-mute recall | MODEL-ONLY | Recall on switch: phase3.cpp:398-400 (destination mutes applied, missing keys false); test "F17/F18 sequence 2: 8 bars, mutes clear" + "F18 mutes recalled on sequence 1" (tests/mod/test_main.cpp:979-988); sidecar round-trip restores track mute (test_main.cpp:1257,1277); MCP mock select_sequence recalls mutes (index.mjs:327-334); companion setMutes/clearMutes store actions (companion/src/store.ts:973-990); mute grid "stored on this sequence" + "Switch sequence and back: these mutes recall." (companion/src/components/Phase3Panels.tsx:297-310); create_sequence copies live mutes (phase3.cpp:1621) | All model-side; status item 4 model-only applied:false (phase3.cpp:825-828). Unit-side pad-mute recall unproven -> capture plan section 3. |
| queue timing | UNKNOWN | No repo code queues or times a mute commit. select_sequence sends stock Program Change immediately (state.cpp:1401-1416); harness unknownClaims "Queue-to-commit light and sound timing" (harness.py:137); phase3.cpp:884 "queue-to-commit timing"; evidence plan "queued switch timing" + "audible/lights setting on/off" at commit (phase3.cpp:864,894) | Nothing to measure in repo; manual/LED/audio report only (harness.py:141). Fail-closed unknown. |

Status counts: PROVEN 0, MODEL-ONLY 2, UNKNOWN 5 (7 table rows).

Evidence design (fixed, prompt line 168 + section 4b): same pad notes in BOTH sequences;
persistent mute proven red+silent BEFORE the switch; then switch; then switch back. The empty
sequence test is INVALID (prompt line 76 empty_sequence_test=INVALID) - both sequences must
carry the same pad notes so silence is attributable to the mute route, not to missing notes.

## 2) Deviation flags - mute_hook, wingman_copy, setting_change

Prompt deviation_flag[mute_hook, wingman_copy, setting_change]. Each deviation route is
default-off or fail-closed, labelled unproven, applied:false until hardware proof; Kramer
confirms the exact list before build/install (prompt DEVIATION; docs/NEXT-BUILD.md:218 item
101 defers "mute hook/copy" explicitly).

1. mute_hook - unit-side stock mute dispatch hook.
   Current state: NO such write exists. Fail-closed evidence: kF18Reason "stock mute
   dispatch hook unpinned, no hardware evidence yet; not applied to unit" (phase3.cpp:38-40);
   status item 4 applied:false (phase3.cpp:825-828); MCP set_mutes/clear_mutes return
   mock:true applied:false (index.mjs:711-728); harness sends markers only (harness.py:138,144).
   Any future unit mute hook must be default-off/fail-closed + capture plan.
2. wingman_copy - Wingman mute copying between sequences.
   Current state: model-side copy only. duplicate_sequence copies mutes in the model
   (phase3.cpp:1648-1670, copy includes mutes map; reason kF17Reason phase3.cpp:1633);
   MCP mock duplicate returns mock:true applied:false (index.mjs:640-648); tool text
   "F17 duplicate a sequence with its bars and mutes" (index.mjs:108). No unit-side copy
   route exists; NEXT-BUILD.md:218 item 101 defers "mute hook/copy". Default-off/fail-closed.
3. setting_change - changing TRACK MUTE STATE PER SEQUENCE on the unit.
   Current state: NO setting-change code exists (no read/write of the unit setting anywhere;
   see table rows 2-4). Plan rule: record original setting first and restore it after
   (phase3.cpp:864,894; harness.py:140-143); failCriteria includes "original setting not
   restored" (phase3.cpp:864). Nothing to switch off; any future setting change must be
   default-off/fail-closed + capture plan with original read + restore proof.

No other G4 deviation routes exist in this piece; no code changes were made.

## 3) Capture plan (G4)

Context (prompt CAPTURE): throwaway project, mod on stock, remove microSD boots stock easy.
Controls/screens below are only prompt-proven facts or repo plan evidence (mod/src/phase3.cpp:
1125 item 4, companion/src/components/Phase3Panels.tsx:38,50, tools/auto-confirm/harness.py:
129-144). No invented buttons/knobs/screens; LED colour = existing Mirror style only (prompt
LED_COLOUR). No safeguards, restore gates or do-not-press warnings (prompt rule 7).

1. Companion: Phase 3 status panel, item 4 "Mutes per sequence", "Capture" button
   (Phase3Panels.tsx:38,50). Marker only; sends no control and guesses no identity
   (phase3.cpp:1132-1133).
2. Make/open throwaway Seq1 and Seq2 and put the SAME pad notes in both (prompt line 168;
   phase3.cpp:1125). Sequence-mode field proven value 0x20ac (prompt FACTS_0.3.32 mode).
   Empty-sequence test is invalid (prompt line 76) - notes must be present in both.
3. In Seq1 press MUTE, tap PAD1 to mute, MUTE off; report pad lights and screen exactly
   (phase3.cpp:1125 step 2). Record RX identity of each press (plan expects "MUTE ch1
   note43, pad ch10 identities", phase3.cpp:1125 evidence; identities are to be recorded,
   not assumed).
4. Record the current TRACK MUTE STATE PER SEQUENCE setting value before switching and
   restore it after (harness.py:140-143; phase3.cpp:864,894). Report the setting screen
   exactly as labelled.
5. Persistent-mute proof: with the same pad notes in both sequences, confirm persistent
   mute shows red + silent BEFORE the switch (prompt line 168). Pad mute red/yellow lights
   are repo plan claims (harness.py:130); report exactly what the lights show.
6. Switch to Seq2 by stock sequence selection; report lights (phase3.cpp:1125 step 3).
   Expected LED TX mapping proven: LED CC equals pressed-button note, values 0 off, 1
   idle, 2 active, 3 SHIFT-available, 6 SHIFT-active (prompt FACTS_0.3.32 led).
7. Mute PAD2 in Seq2 (phase3.cpp:1125 step 4); report lights.
8. Switch back to Seq1; report whether PAD1 mute returned and PAD2 did not
   (phase3.cpp:1125 step 5). Audio presence/absence measured from WAV (harness.py:139).
9. Queue-to-commit timing: at each switch commit report light and sound timing
   (harness.py:137,141). This stays unknown in repo; it is measured on unit only.
10. Close/exit: press B1. Expected: returns to prior screen; popup field none 0x3080 if a
    popup was open (prompt FACTS_0.3.32 close=B1->none, none=0x3080).

## 4) Tests

Exist:
- tests/mod/test_main.cpp:979-988: set_mutes then switch clears mutes ("F17/F18 sequence
  2: 8 bars, mutes clear", 982-984) and switch back recalls ("F18 mutes recalled on
  sequence 1", 985-988).
- tests/mod/test_main.cpp:1257,1277: sidecar round-trip restores track mute.
- companion/mcp-server/test.mjs:179-182: set_mutes/get_mutes/clear_mutes mock behavior.
- tools/auto-confirm/harness.py:129-144: group-4 confirm plan; marker + evidence sources
  only (projectCompare/audio/ledEvents), no automated unit mute route.

Missing:
- set_mute single-track path incl. syncCurrentSequenceUnlocked (state.cpp:1453-1456): no
  behavioural test; "set_mute" appears only in the EXPECTED tool list
  (companion/mcp-server/test.mjs:7; no call in tests/mod or test.mjs).
- MCP mock select_sequence mute recall (index.mjs:327-334): no behavioural test;
  test.mjs never calls select_sequence (only EXPECTED list, test.mjs:7).
- phase3_status item 4 status string: test_main.cpp:1002-1007 asserts item 8
  "partial-route" only; item 4 "model-only" is not asserted anywhere.
- Solo per-sequence storage/recall: no code (state.cpp:1457-1459 live-only) and no test.
- TRACK MUTE STATE PER SEQUENCE setting read/restore/off mechanism: no code, no test.
- Queue-to-commit timing: no code, no test.
- Unit-side persistent mute route: no route (kF18Reason, phase3.cpp:38-40), no test;
  status item 4 stays model-only until the section 3 capture run.
