# Phase 3 review - G2 Quantize Strength / Humanize / Spread transforms
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only; no code changes in this piece, no commit.
Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY = code
exists with applied:false/mock/model-only status; UNKNOWN = no repo evidence.

Prompt scope (G2_TRANSFORM): strength, humanize, spread, exact_tests[before, after, undo, save,
reload], no_retest[stock_time_correct, rec_quantize], deviation_flag[wingman_note_transform].

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| Strength | MODEL-ONLY | mod/include/wingman/wingman.hpp:452-461 `QuantizeSettings` (strength default 1, line 455); mod/src/phase3.cpp:144-160 `quantizeTick` (nearest slot, halves round up, strength blend, swing on odd slots); mod/src/phase3.cpp:1348-1355 strength 0-1 validation in `set_rec_quantize`; mod/src/phase3.cpp:1436-1443 per-call override; mod/src/state.cpp:1740-1746 rec quantize snaps `add_note` startTick; mod/src/phase3.cpp:688 `applied = false`, reason kF05Reason (phase3.cpp:32-34); mod/src/phase3.cpp:816-819 status item 2 "model-only", appliedRoute false; companion/mcp-server/index.mjs:102 tool, index.mjs:576,590,602-606 mock handler (`mock: true, applied: false` index.mjs:581); companion/src/components/Phase3Panels.tsx:172-174 Strength knob; companion/src/store.ts:403-409,866-870 local mirror; companion/src/types.ts:701 clamp | Model-only shared-model setting; stock sequence/step dispatch hook unpinned, no hardware evidence (phase3.cpp:32-34). Prompt FACTS_0.3.32 has no strength fact. Stock Time Correct/Rec Quantize is documented stock, not retested (section 2). |
| Humanize | MODEL-ONLY | mod/include/wingman/wingman.hpp:457-460 humanizeTicks/humanizeVelocity/humanizeLengthTicks/humanizeSeed (seed default 1, "deterministic: same seed, same result"); mod/src/phase3.cpp:161-176 `humanizeTickOffset`/`humanizeVelocityOffset`/`humanizeLengthOffset` (seed+noteId+salt, bounded +/- amount); mod/src/phase3.cpp:1364-1391 set_rec_quantize validation; mod/src/phase3.cpp:1504-1523 humanize_notes mutates tick/length/velocity, preview reports without mutating; applied:false phase3.cpp:688; companion/mcp-server/index.mjs:104 tool, index.mjs:578-580,608-611 mock (`mock: true, applied: false` index.mjs:621-622); companion/src/components/Phase3Panels.tsx:178-190 knobs + "Humanize selection" button; companion/src/store.ts:871-875 local mirror; docs/NEXT-BUILD.md:218 item 101 "group2 Strength/Humanize (timing/velocity/length)/Spread (tick/tune/slice) transforms with one-level snapshot undo_phase3 ... model-only applied:false" | Deterministic seeded math is tested host-side (tests/mod/test_main.cpp:861-872,1137-1138) but never applied to the unit; no hardware-proven humanize fact in prompt. |
| Spread | MODEL-ONLY | mod/src/phase3.cpp:193-198 `spreadTick` (even redistribution, first note at startTick; mod/include/wingman/wingman.hpp:488-490 declaration); mod/src/phase3.cpp:1420-1425 spreadMode tick/tune/slice + spreadSemitones -24..24 validation; mod/src/phase3.cpp:1524-1545 tune/slice modes; mod/src/phase3.cpp:1542-1544 tick mode; applied:false phase3.cpp:688; companion/mcp-server/index.mjs:105 tool, index.mjs:612-615 mock (tick only); companion/src/components/Phase3Panels.tsx:191 "Spread selection evenly" button; companion/src/store.ts:876-880 local mirror; docs/NEXT-BUILD.md:218 item 101 | tune/slice modes exist only in mod/src/phase3.cpp (no test, no MCP tool field, no UI control found). No hardware-proven spread fact in prompt. |
| Exactness before/after | MODEL-ONLY | Transform results report per-note before/after: mod/src/phase3.cpp:1496-1557 moves array (noteId, fromTick, toTick, velocity), result notesConsidered/notesChanged/seed/preview (phase3.cpp:1567-1575); preview mode needs no confirm and does not mutate (phase3.cpp:1401-1403); tests/mod/test_main.cpp:939-946 quantize lands notes on grid (after), 947-953 rec quantize snaps 30->24, 955-965 humanize offsets bounded by amount, 966-971 spread first note at range start, 1100-1103 preview does not mutate; companion/mcp-server/test.mjs:148-159 MCP mock confirm gate + on-grid + seed reported + bounded offsets; tools/auto-confirm/harness.py:108-109 plan evidence "project tick/length/automation compare", "undo project compare"; mod/src/phase3.cpp:1123 capture step 4 "Play back and report timing change" | Before/after exactness is model-side only (moves logs + host tests). Unit before/after playback proof is pending hardware (phase3.cpp:819 nextProof "throwaway sequences: recorded notes change on unit"; phase3.cpp:862 confirm item 2 pass/fail criteria). |
| Undo | MODEL-ONLY | mod/src/phase3.cpp:1494 `snapshotTrack(t, name)` before each destructive transform; snapshot lambda phase3.cpp:733-737 (notes + automation); mod/src/phase3.cpp:738-750 `undo_phase3` restores them, reason "0.3.26 snapshot undo in shared model; unit route unproven, applied:false" (phase3.cpp:740); one-level snapshot struct mod/include/wingman/wingman.hpp:638-639; tested only for automation erase (tests/mod/test_main.cpp:1119-1124) | Snapshot covers notes, so transform tick/velocity/length changes are restorable in the model. No test that undo restores transform note ticks; unit undo route unproven. Stock Time Correct undo is documented stock (phase3.cpp:872) and not retested. |
| Save | MODEL-ONLY | mod/src/state.cpp:1560-1589 `save_project` (model only, kProjectReason state.cpp:56-58 "stock project save/load hook unpinned, no hardware evidence yet; not applied to unit"); quantize settings persisted in sidecar phase3 JSON (mod/src/phase3.cpp:357-368 `quantizeToJsonUnlocked`, phase3.cpp:406-414 phase3ToJsonUnlocked line 414; mod/src/state.cpp:450 top-level quantize, state.cpp:936-941 writeToSidecar); notes persisted in phase2 (state.cpp:939) | Prompt FACTS_0.3.32: project_save_popup=NOT_OPENED - stock save route unproven on unit. |
| Reload | MODEL-ONLY | mod/src/phase3.cpp:560-594 `loadPhase3Json` parses quantize (recQuantizeEnabled/gridTicks/strength/swing/humanizeTicks/humanizeVelocity/humanizeSeed, range-checked), applied at phase3.cpp:662; mod/src/state.cpp:942-952 `readFromSidecar`; sidecar round-trip test covers page/sequences/mutes/metronome/automation only (tests/mod/test_main.cpp:1249-1292); phase2 round-trip checks note count/velocity, not exact startTick (tests/mod/test_main.cpp:569-614, checks at 593-595) | Quantize parse code exists but the phase3 round-trip test never sets/reads quantize, and no test round-trips transformed note ticks. Unit reload survival unproven (prompt: Project Save popup never opened). |

Status counts: PROVEN 0, MODEL-ONLY 7, UNKNOWN 0.

## 2) No-retest scope (documented stock Time Correct / Rec Quantize)

Prompt: "Stock Time Correct/Rec Quantize known. Do not retest documented stock behaviour."
Repo evidence of the documented stock set: tools/auto-confirm/harness.py:101-103 ("Stock Rec
Quantize on/off, Q grid, Time Correct selected/All, Q/Shift/Swing, Do It, undo"; "RT Swing is
live playback shift and does not rewrite notes"; "No stock quantise-strength, Humanize, or
Spread note feature"); mod/src/phase3.cpp:872 ("Akai manual: Rec Quantize, Time Correct
selected/All Q/Shift/Swing/Do It/Cancel/undo, RT Swing live behaviour. Do not retest documented
stock controls."); docs/NEXT-BUILD.md:217 item 100 (manual-first, documented stock not
retested). These stock controls stay untouched by this piece; nothing below proposes retesting
them. Stock Time Correct popup open/close is already hardware-proven (prompt FACTS_0.3.32:
time_correct=0x3100, close=B1->none 0x3080) and is only referenced in the capture plan below.

## 3) Deviation flag - wingman note transforms

- Current state: NO runtime writes exist. All three transform commands are model-only,
  `applied = false` (mod/src/phase3.cpp:688), reason kF05Reason "F05 model only: stock
  sequence/step dispatch hook unpinned, no hardware evidence yet; not applied to unit"
  (mod/src/phase3.cpp:32-34, set at phase3.cpp:1320,1400). MCP mock handlers return
  `mock: true, applied: false` (companion/mcp-server/index.mjs:581,621-622); companion panel
  states "All three are model edits until the unit sequence hook is pinned"
  (companion/src/components/Phase3Panels.tsx:193-197).
- Default-off / fail-closed evidence: destructive-confirm gate for all three transforms
  (mod/src/phase3.cpp:689-696,1403; test tests/mod/test_main.cpp:936-938), MCP DESTRUCTIVE
  refusal before any unit traffic in both modes (companion/mcp-server/index.mjs:154-156,
  168-170,182,298; test companion/mcp-server/test.mjs:148), preview/dry-run needs no confirm
  and does not mutate (mod/src/phase3.cpp:1401-1403), range/seed/strength bounds
  (mod/src/phase3.cpp:1327-1391,1427-1485), harness sends no runtime transform write
  (tools/auto-confirm/harness.py:100-113, marker only).
- Any future runtime write requires Kramer confirmation before build/install:
  docs/NEXT-BUILD.md:217 item 100 "any future runtime loop/automation/transform/range/
  committed-page writes require confirmation"; prompt DEVIATION rule default=off_or_fail_closed,
  label=unproven, applied=false, build_install_gate=I_confirm_exact_deviation_list_first.
- G2 deviation list (each default-off/fail-closed/unproven/applied:false until hardware proof;
  not built/installed until Kramer confirms the exact list):
  1. `quantize_notes` runtime note-tick write (moves note startTick towards the grid, incl.
     swing delay of odd grid slots).
  2. `humanize_notes` runtime note tick/velocity/length write (seeded offsets).
  3. `spread_notes` runtime note write (tick redistribution; tune/slice variants).
- Related unproven unit routes referenced by this group, listed for completeness, not new
  deviations: `undo_phase3` unit route unproven (mod/src/phase3.cpp:740); rec quantize snap on
  `add_note` is a shared-model write only (mod/src/state.cpp:1740-1746).

## 4) Capture plan (G2)

Context (prompt CAPTURE): throwaway project, mod on stock, remove microSD boots stock easy.
Controls/screens below are only prompt-proven facts or repo capture-plan evidence
(mod/src/phase3.cpp:1123 item 2 capture text, companion/src/components/Phase3Panels.tsx:36,50).
No invented buttons/knobs/screens; documented stock behaviour is not retested (section 2).

1. Companion: Phase 3 status panel, "Capture 2" button (companion/src/components/
   Phase3Panels.tsx:36,50). Marker only; sends no control (mod/src/phase3.cpp:1132-1133
   "Marker sends no control and guesses no identity").
2. SEQ RECORD, PLAY, tap PAD 1 four times deliberately off-grid, STOP, SEQ RECORD off
   (mod/src/phase3.cpp:1123 step 2). SEQ RECORD identity measured ch1 note 80, PAD ch10
   (prompt FACTS_0.3.32 buttons_ch1 SEQREC80; phase3.cpp:1123 evidence "pad ch10 notes/
   timing"). Expected screen: Sequence screen; mode field proven value 0x20ac (prompt
   FACTS_0.3.32 mode sequence=0x20ac). Report the screen exactly.
3. Open stock Time Correct/quantize as labelled on screen, set 1/16, apply to throwaway,
   report screen (mod/src/phase3.cpp:1123 step 3). Time Correct popup proven 0x3100
   (prompt FACTS_0.3.32); report only what the stock screen shows, do not retest the
   documented controls (phase3.cpp:872).
4. Play back and report timing change (mod/src/phase3.cpp:1123 step 4). Expected: reported
   by ear/screen only; no Wingman transform audio is expected because no runtime write
   exists (section 3).
5. Undo via stock Time Correct undo as labelled on the stock screen (documented stock,
   phase3.cpp:872); report screen. Humanize/spread have no claimed stock route; do not hunt
   menus (mod/src/phase3.cpp:1123 step 3); record "no stock humanize/spread control"
   (tools/auto-confirm/harness.py:104) and continue.
6. Save the throwaway project the normal stock way - do not invent an open combo (prompt
   no-guess default 6; Project Save popup NOT_OPENED, prompt FACTS_0.3.32); reload it;
   report whether the transformed note starts survived (exact_tests save/reload;
   docs/NEXT-BUILD.md:218 item 101 "before/after/undo/save/reload ... until throwaway
   hardware proof").
7. Close/exit: press B1. Expected: returns to prior screen; popup field none 0x3080 if a
   popup was open (prompt FACTS_0.3.32 close=B1->none, none=0x3080).

Expected light/sound: LED TX mapping proven - LED CC equals pressed-button note, values 0 off,
1 idle, 2 active, 3 SHIFT-available, 6 SHIFT-active (prompt FACTS_0.3.32 led).

## 5) Tests

Exist:
- tests/mod/test_main.cpp:847-877 pure F05 math: quantizeTick on-grid/nearest/half-up/
  strength 0/strength 0.5/swing odd+even/quarter grid/zero grid; humanizeTickOffset
  deterministic+bounded/varies per note/amount 0; humanizeVelocityOffset deterministic;
  spreadTick evenly across range/single note at start.
- tests/mod/test_main.cpp:929-971 model commands: set_rec_quantize model-only applied:false
  (930-935); quantize needs confirm (936-938); quantize lands notes on grid (939-946); rec
  quantize snaps recorded note 30 -> 24 (947-953); humanize reports seed + bounded offsets
  (955-965); spread first note at range start (966-971).
- tests/mod/test_main.cpp:1100-1103 quantize preview needs no confirm and does not mutate.
- tests/mod/test_main.cpp:1119-1124 undo_phase3 restores (automation erase case).
- tests/mod/test_main.cpp:1137-1138 humanizeLengthOffset deterministic (0.3.26).
- companion/mcp-server/test.mjs:145-160 MCP mock F05: confirm gate, moves on 16th grid,
  seed reported, offsets bounded, spread first note at start.
- tools/auto-confirm/harness.py:100-113 group-2 confirm plan (marker-only; no runtime
  transform write sent).

Missing:
- Undo restoring transform note ticks/velocity/length: no test. undo_phase3 is tested only
  for automation erase (tests/mod/test_main.cpp:1119-1124); snapshot covers notes
  (mod/include/wingman/wingman.hpp:638) but no test runs transform -> undo -> compare.
- Quantize settings sidecar save/reload round-trip: parse exists (mod/src/phase3.cpp:560-594)
  but the phase3 round-trip test covers page/sequences/mutes/metronome/automation only
  (tests/mod/test_main.cpp:1249-1292).
- Transformed note startTick exact-value round-trip: phase2 round-trip checks note count and
  velocity only (tests/mod/test_main.cpp:593-595), not post-transform startTick.
- spreadMode tune/slice: no test anywhere (code only, mod/src/phase3.cpp:1424,1524-1541).
- Preview test exists for quantize only (tests/mod/test_main.cpp:1100-1103); humanize/spread
  preview untested.
- Unit before/after/undo/save/reload survival of transforms: hardware proof pending
  (mod/src/phase3.cpp:819 nextProof "throwaway sequences: recorded notes change on unit").
- Numeric swing/RT Swing display mapping: unknown claim (mod/src/phase3.cpp:882;
  tools/auto-confirm/harness.py:107); no test.

