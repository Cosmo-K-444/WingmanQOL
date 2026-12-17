# Phase 3 review ??? G1 Track View (selection loop, volume/filter fades, probability-zero)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only; no code changes in this piece, no commit.
Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY = code
exists with applied:false/mock/model-only status; UNKNOWN = no repo evidence.

Prompt scope (G1_TRACK): selection_loop_partbar, fade[volume,filter], probability_zero, undo,
restore, save, reload, tests, deviation_flag[runtime_loop_automation_probability_write].

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| Selection loop | MODEL-ONLY | mod/src/phase3.cpp:1231-1255 `set_selection_loop` (reason kF04Reason, phase3.cpp:29-31); mod/src/phase3.cpp:789-793 `clear_selection_loop`; mod/src/phase3.cpp:397 loop cleared on sequence switch (`loadSequenceUnlocked`); mod/src/phase3.cpp:688 `applied = false`; mod/include/wingman/wingman.hpp:442-451 `TrackSelectionState` (loopEnabled default false); companion/mcp-server/index.mjs:100,127 tools, index.mjs:547-554 mock handler (`mock: true, applied: false`); companion/src/components/Phase3Panels.tsx:125-135 companion UI toggle; docs/NEXT-BUILD.md:218 item 101 "group1 selection loop only, clear_selection_loop + loop clears on sequence switch" | Model-only shared-model state; stock Track View selection-loop dispatch hook unpinned, no hardware evidence (phase3.cpp:29-31). Prompt FACTS_0.3.32 LOOP74 is the measured LOOP/REVERSE button identity, not selection-loop proof. |
| Volume fade | MODEL-ONLY | mod/src/phase3.cpp:1256-1316 `apply_selection_fades` (confirm-gated, reason kF04Reason, applied:false phase3.cpp:688); mod/include/wingman/wingman.hpp:386-387 `NoteState.fadeInTicks/fadeOutTicks`; companion/mcp-server/index.mjs:101 tool, index.mjs:555-571 mock handler (`mock: true, applied: false`); companion/src/components/Phase3Panels.tsx:115-118 "Fade in" knob | Code is a generic per-note tick fade; it does NOT identify a volume-specific stock parameter. Volume/filter fade parameter identity is an unknown claim (phase3.cpp:881; tools/auto-confirm/harness.py:89-90). No hardware-proven fade fact in prompt. |
| Filter fade | MODEL-ONLY | Same generic code as volume fade: mod/src/phase3.cpp:1256-1316, mod/include/wingman/wingman.hpp:386-387, companion/mcp-server/index.mjs:555-571, companion/src/components/Phase3Panels.tsx:119-122 "Fade out" knob | Same caveat: generic note fade only, no filter-specific parameter identity in repo code. |
| Probability-zero | UNKNOWN | No code. "probability" appears only in plan/status text: mod/src/phase3.cpp:861,871,881,891; tools/auto-confirm/harness.py:91-92; docs/NEXT-BUILD.md:217-218 (group1 probability unknown until unit evidence). No probability field in NoteState/TrackSelectionState (wingman.hpp:379-390, 442-451). | No hardware-proven prompt fact about probability. Fail-closed: no route, no test, label unknown. |
| Undo | MODEL-ONLY | mod/src/phase3.cpp:738-750 `undo_phase3`, reason "0.3.26 snapshot undo in shared model; unit route unproven, applied:false" (phase3.cpp:740) | One-level snapshot holds notes + automation only (mod/include/wingman/wingman.hpp:638), so note fades (stored in NoteState) are covered; selection/loop state is NOT snapshotted. Tested for automation erase (tests/mod/test_main.cpp:1119-1124); no G1-specific undo test. |
| Restore | UNKNOWN | No dedicated restore command/route found in mod/src/phase3.cpp, mod/src/state.cpp, companion/mcp-server/index.mjs. "save/reload restore" is an unknown claim (tools/auto-confirm/harness.py:88); phase3.cpp:882 mentions sidecar restore only in G2 text. | Fail-closed: label unknown. |
| Save | MODEL-ONLY | mod/src/state.cpp:1560-1589 `save_project` (model only, kProjectReason state.cpp:56-58 "stock project save/load hook unpinned, no hardware evidence yet; not applied to unit"); mod/src/state.cpp:936-940 `writeToSidecar` persists phase3 JSON incl. trackView (mod/src/phase3.cpp:406-413) | Prompt FACTS_0.3.32: project_save_popup=NOT_OPENED ??? stock save route unproven on unit. |
| Reload | MODEL-ONLY | mod/src/state.cpp:1554-1559 `load_project` (model only, kProjectReason); mod/src/state.cpp:942-946 `readFromSidecar`; trackView parse incl. loop/fades mod/src/phase3.cpp:522-558; note fadeInTicks import mod/src/state.cpp:831-834 | Sidecar round-trip test exists but covers page/sequences/mutes/metronome/automation only, NOT trackView (tests/mod/test_main.cpp:1249-1292). Unit reload survival unproven (phase3.cpp:815 nextProof). |

Status counts: PROVEN 0, MODEL-ONLY 6, UNKNOWN 2.

## 2) Deviation flag ??? runtime loop / automation / probability writes

- Current state: NO runtime writes exist. Every F04 route is model-only, `applied = false`
  (mod/src/phase3.cpp:688), reason kF04Reason "stock Track View selection/loop/fade dispatch
  hook unpinned, no hardware evidence yet; not applied to unit" (mod/src/phase3.cpp:29-31).
  MCP mock handlers return `mock: true, applied: false` (companion/mcp-server/index.mjs:545,553,570).
- Default-off / fail-closed evidence: loopEnabled defaults false (wingman.hpp:446), fade ticks
  default 0 (wingman.hpp:449-450), `apply_selection_fades` requires confirm:true unless preview
  (mod/src/phase3.cpp:1258-1260, test tests/mod/test_main.cpp:916-918), destructive-confirm gate
  (mod/src/phase3.cpp:689-696).
- Harness sends no runtime loop/fade/probability write (tools/auto-confirm/harness.py:97-98).
- Any future runtime write requires Kramer confirmation before build/install: docs/NEXT-BUILD.md:217
  item 100 "any future runtime loop/automation/transform/range/committed-page writes require
  confirmation"; prompt DEVIATION rule default=off_or_fail_closed, label=unproven, applied=false,
  build_install_gate=I_confirm_exact_deviation_list_first.
- G1 deviation list (each default-off/fail-closed/unproven/applied:false until hardware proof;
  not built/installed until Kramer confirms the exact list):
  1. Runtime selection-loop write (part-bar loop survival).
  2. Volume/filter fade parameter writing.
  3. Probability-zero gate/preservation write.

## 3) Capture plan (G1)

Context (prompt CAPTURE): throwaway project, mod on stock, remove microSD boots stock easy.
Controls/screens used below are only prompt-proven facts or repo capture-plan evidence. No
invented knob presses, buttons, screens, Save/Reload/Back buttons.

1. Companion: Phase 3 status panel, "Capture 1" button (companion/src/components/Phase3Panels.tsx:35,50).
   Marker only; sends no control (tools/auto-confirm/harness.py:97).
2. Press physical SEQ (repo capture line mod/src/phase3.cpp:1122 "Physical SEQ"; SEQ/STEP EDIT is a
   real panel control, docs/NEXT-BUILD.md:88; synthetic identity note 7, companion/mcp-server/index.mjs:508).
   Expected screen: Sequence screen; mode field proven value 0x20ac (prompt FACTS_0.3.32 mode
   sequence=0x20ac). Report the screen exactly.
3. On the Sequence screen, select a small note range using only labelled screen controls/encoder
   exactly as shown (repo capture line mod/src/phase3.cpp:1122 step 3); report screen each press.
   Stock has no Track View/selection-loop/fade editor on Sample (harness.py:85-86): if nothing is
   labelled, record "no stock selection control" and continue; do not hunt menus (same wording as
   mod/src/phase3.cpp:1123).
4. Change one note fade only if stock labels it (mod/src/phase3.cpp:1122 step 5); report screen.
   Otherwise record "no stock fade control".
5. Close/exit: press B1. Expected: returns to prior screen; popup field none 0x3080 if a popup was
   open (prompt FACTS_0.3.32 close=B1->none, none=0x3080).
6. Save the throwaway project the normal stock way ??? do not invent an open combo (prompt no-guess
   default 6); reload it; report whether selection/loop/fade state survived (mod/src/phase3.cpp:1122
   step 6).
7. Probability-zero: no proven stock probability control exists in prompt or repo evidence, so no
   capture step can be written without inventing a control. Record unknown; no button press
   (harness.py:91-92,95-96).
Expected light/sound: LED TX mapping proven ??? LED CC equals pressed-button note, values 0 off,
1 idle, 2 active, 3 SHIFT-available, 6 SHIFT-active (prompt FACTS_0.3.32 led). No Wingman
loop/fade audio is expected: no runtime write exists (section 2).

## 4) Tests

Exist:
- tests/mod/test_main.cpp:905-910 set_track_selection model-only, selected note count.
- tests/mod/test_main.cpp:911-915 set_selection_loop enabled.
- tests/mod/test_main.cpp:916-918 apply_selection_fades refuses without confirm:true.
- tests/mod/test_main.cpp:919-927 apply_selection_fades writes note fades in model.
- tests/mod/test_main.cpp:1133-1136 clear_selection_loop.
- tests/mod/test_main.cpp:1249-1292 phase3 sidecar round-trip (does NOT cover trackView).
- companion/mcp-server/test.mjs:137-141 MCP mock track-view selection/loop/fades + confirm gate.
- tools/auto-confirm/harness.py:84-99 group-1 confirm plan (marker-only, no runtime write).

Missing:
- Probability-zero: no test (no code exists).
- Loop cleared on sequence switch (mod/src/phase3.cpp:397): no direct host test found.
- TrackView (selection/loop/fades) sidecar save/reload round-trip: not covered by
  tests/mod/test_main.cpp:1249-1292.
- Undo of G1 state: undo_phase3 tested only for automation erase (tests/mod/test_main.cpp:1119-1124);
  no test that undo restores note fades; snapshot excludes selection/loop (wingman.hpp:638).
- Runtime loop/fade/probability write survival: no route exists (section 2), so no test possible.
- Unit save/reload survival of selection/loop/fades: hardware proof pending
  (mod/src/phase3.cpp:815 nextProof "throwaway project: unit selection/loop/fades survive save/reload").
