# Phase 3 review - G6 Automation erase (parameter map, range erase by type/owner/parameter/tick range, undo snapshot, thinning, special IDs)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes, no commit.
Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY = code
exists with applied:false/mock/model-only status; UNKNOWN = no repo evidence.

Prompt scope (G6_AUTOMATION, prompt line 81-82 and section 6, prompt line 209-213):
"parameter_map,range_erase[type,owner,parameter,tick_range],undo_snapshot,thinning,special_ids,
tests,deviation_flag[external_write,forced_write,direct_erase]". Prompt line 210: "Stock
whole-lane erase known." Prompt rule 9 (line 170): "Automation: no invented parameter IDs.
Unknown type/owner/parameter/tick range fail-closed." Prompt DEVIATION (line 59-60): deviation
routes default-off/fail-closed, labelled unproven, applied:false until hardware proof; Kramer
confirms the exact list before build/install.

Hardware-proven prompt facts relevant to G6: ERASE ch1 note9 and SEQ RECORD ch1 note80
measured (prompt FACTS_0.3.32 buttons_ch1, prompt:34; also prompt:146); close B1->none
0x3080 (prompt:30). Stock whole-lane erase is a prompt-stated known fact (prompt:210).
PLAY ch1 note82 / STOP ch1 note81 are repo mappings (companion/mcp-server/index.mjs:508),
not prompt-proven; cited as repo evidence only.

Repo F23 model state: kF23Reason "F23 model only: stock automation dispatch hook unpinned,
no hardware evidence yet; not applied to unit" (mod/src/phase3.cpp:45-47). Every Phase 3
command starts applied = false (phase3.cpp:688). Status item 6 "Erasing automation" is
"model-only", applied false, "range/param erase with preview count and confirm gate in model;
stock hold-ERASE lane clear unchanged" (phase3.cpp:833-837; MCP status mirror
companion/mcp-server/index.mjs:483). docs/NEXT-BUILD.md:217 item 100 keeps "group6 parameter
map/range erase ... unknown until unit evidence" and requires confirmation for "any future
runtime loop/automation/transform/range/committed-page writes"; docs/NEXT-BUILD.md:218 item
101 records "group6 automation range erase refuses unknown lane (param required), snapshot
undo" and "transforms/erase/loop/popup routes remain model-only applied:false until
throwaway hardware proof". The companion Automation panel erases only inside the Track View
selection, confirm-gated, labelled "Erasing is a model edit ... until the unit automation
hook is pinned" (companion/src/components/Phase3Panels.tsx:412,443-450). Lane names in the
UI (volume/pan/filter/resonance, Phase3Panels.tsx:416) and the AutomationPoint comment
(wingman.hpp:393) are model-side strings, not unit parameter IDs.

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| Stock whole-lane erase known | PROVEN | prompt section 6a line 210 "Stock whole-lane erase known"; repo corroboration: "stock whole-lane erase real" (phase3.cpp:866), "Akai manual: K1-K3/fader automation recording and hold-ERASE plus parameter control whole-lane erase with confirm" (phase3.cpp:876), harness known route "Stock whole-lane erase: hold ERASE, move knob/fader, confirmation menu, B3 continue, B1 cancel" (tools/auto-confirm/harness.py:163-164) | Prompt-stated known fact; capture plan section 3 step 4-5 exercises it. ERASE ch1 note9 measured (prompt:34). |
| parameter map (unit parameter identity map) | UNKNOWN | Explicit unknown claim: "Automation parameter map, Wingman range erase, thinning, special IDs, count-in automation gate" (phase3.cpp:886); harness unknownClaims "Parameter identity map for Wingman writing/erasing" (harness.py:165); fail criteria "Parameter ID/owner/thinning/count-in gate or event evidence missing" (phase3.cpp:866); NEXT-BUILD.md:217 item 100 | No unit parameter ID code anywhere. UI lane names volume/pan/filter/resonance (Phase3Panels.tsx:416) are model strings. Fail-closed: erase_automation refuses empty param, "refusing to guess lane" (phase3.cpp:2029). No invented IDs (prompt rule 9 line 170). |
| range erase by type | UNKNOWN | Harness plan text "Range erase by type/owner/parameter/tick" (harness.py:166); confirm criteria mention type/owner compare (phase3.cpp:866); no type filter in model code: erase predicate is tick-range + param only (phase3.cpp:2052-2062) | No type filtering code exists. Fail-closed unknown; capture plan only. |
| range erase by owner | UNKNOWN | Same plan texts (harness.py:166; phase3.cpp:866,886); no owner field in AutomationPoint (wingman.hpp:391-396: id/param/tick/value only) | No owner concept in repo model. Fail-closed unknown. |
| range erase by parameter | MODEL-ONLY | Model: param filter in erase predicate (phase3.cpp:2058-2059), lane required (phase3.cpp:2029), pointsErased/pointsRemaining reported (phase3.cpp:2067-2071); preview count without delete (phase3.cpp:2038-2050); protocol.md:355-361; tests/mod/test_main.cpp:1084-1099 (add/get/preview, preview ok && !applied), 1104-1114 (confirm gate, in-range only, !applied), 1116-1118 (refuses unknown lane); MCP mock applied:false (index.mjs:761-773), test.mjs:197-205 | Status item 6 model-only applied:false (phase3.cpp:833-837; kF23Reason phase3.cpp:45-47). Unit route unproven. |
| range erase by tick range | MODEL-ONLY | Model: startTick/endTick range args, erase range [startTick, endTick) (phase3.cpp:2032-2036,2055-2057; protocol.md:357,360-361); tests/mod/test_main.cpp:1108-1114 (tick 0-384 removes 1 of 2 points); MCP mock index.mjs:765-769; test.mjs:202-204 | Same model-only status; confirm-gated (phase3.cpp:689-696,2030). |
| undo snapshot | MODEL-ONLY | snapshotTrack copies notes+automation before destructive erase (phase3.cpp:733-737,2031); undo_phase3 restores them, reason "0.3.26 snapshot undo in shared model; unit route unproven, applied:false" (phase3.cpp:738-750); one-level snapshot struct (wingman.hpp:638-639); tested (test_main.cpp:1119-1124: undo ok && !applied, exact point count restored); harness evidence "undo compare" (harness.py:169-170) | Unit undo route unproven; model-side only. |
| thinning | UNKNOWN | Plan text only: harness unknownClaims "Event thinning, special parameter IDs, count-in automation gate" (harness.py:168); phase3.cpp:866 fail criteria, :886 unknownClaim; no thinning code anywhere in repo | Fail-closed unknown. |
| special IDs | UNKNOWN | Same plan texts (harness.py:168; phase3.cpp:866,886); no special-ID handling in code; point ids are plain incrementing model ids (phase3.cpp:2013; state.cpp:856-859,1654-1655) | Fail-closed unknown; no invented IDs. |
| count-in automation gate | UNKNOWN | harness.py:168; phase3.cpp:866 ("count-in gate ... evidence missing"), :886; no count-in automation code in repo | Fail-closed unknown. |

Status counts: PROVEN 1, MODEL-ONLY 4, UNKNOWN 5 (10 table rows).

## 2) Deviation flags - external_write, forced_write, direct_erase

Prompt deviation_flag[external_write,forced_write,direct_erase] (prompt line 82; section 6d
line 213 "Flag deviation: external automation writing, forced Write, direct erase"). Each
route is default-off or fail-closed, labelled unproven, applied:false until hardware proof;
Kramer confirms the exact list before build/install (prompt DEVIATION line 59-60;
docs/NEXT-BUILD.md:217 item 100: automation/range writes require confirmation).

1. external_write - external automation writing to the unit.
   Current state: NO unit-side automation write code exists. add_automation_point writes only
   the model track state and sorts model points (phase3.cpp:1993-2025); every Phase 3 command
   reports applied:false (phase3.cpp:688) with kF23Reason "not applied to unit"
   (phase3.cpp:45-47); MCP mirror is mock:true applied:false (index.mjs:749-759). No helper
   automation route (no automation matches in mod/include/wingman/helper.hpp).
   Default-off/fail-closed, applied:false. Standalone note: automation-writing routes would
   change standalone playback and stay throwaway/undo gated (NEXT-BUILD.md:217 item 100).
2. forced_write - forced Write bypassing the confirm gate.
   Current state: NO bypass exists. Model refuses destructive commands without confirm:true
   (phase3.cpp:689-696; erase/clear gate at phase3.cpp:2030); MCP refuses DESTRUCTIVE tools
   including erase_automation/clear_automation without confirm:true in both modes before any
   unit traffic (index.mjs:154-175,182,298). Tested: test_main.cpp:1104-1107 ("F23 erase
   needs confirm"), test.mjs:202 (erase without confirm isError). Fail-closed, applied:false.
3. direct_erase - direct erase of unit automation.
   Current state: model-side direct removal only: remove_if over t->automation
   (phase3.cpp:2052-2062), snapshot-first (phase3.cpp:2031). Unit automation data route is
   unproven: "Range erase stays model-only until unit automation data route is proven"
   (phase3.cpp:1127); route text "Wingman range erase only with parameter map, confirm and
   undo snapshot evidence" (phase3.cpp:896); stock whole-lane erase left to stock
   (phase3.cpp:896,866). Default-off/fail-closed, applied:false.

No other G6 deviation routes exist in this piece; no code changes were made.

## 3) Capture plan (G6) - stock whole-lane erase, parameter identity evidence

Context (prompt CAPTURE line 61-63, rule 7 line 254): throwaway project, mod on stock,
remove microSD boots stock easy. No safeguards, restore gates or do-not-press warnings.
Controls/screens below are only prompt-proven facts or repo plan evidence
(phase3.cpp:1127 item 6 plan, harness.py:160-175, Phase3Panels.tsx:40). LED colour =
existing Mirror style only (prompt LED_COLOUR line 64). No invented buttons/knobs/screens.

1. Companion: Phase 3 status panel item 6 "Erasing automation", "Capture" button
   (Phase3Panels.tsx:40). Marker only; sends no control and guesses no identity
   (phase3.cpp:1118-1137, marker "phase3_item6", appliedRoute false).
2. Record: select PAD1 (ch10 pad notes, repo mapping index.mjs:508), press SEQ RECORD
   (ch1 note80 measured, prompt:34), press PLAY (ch1 note82, repo mapping index.mjs:508),
   turn K1 slowly up then down, press SEQ RECORD off, press STOP (ch1 note81, repo mapping
   index.mjs:508). Report the screen exactly. Sequence-mode field proven value 0x20ac
   (prompt FACTS_0.3.32 mode). Evidence: K1 CC16 values during record (phase3.cpp:1127).
3. Play back with PLAY (note82); report whether the parameter moves (automation audible/
   visible movement, phase3.cpp:1127 step 3).
4. Stock whole-lane erase: hold stock ERASE (ch1 note9 measured, prompt:34) and move K1 once
   to clear its lane; report the screen. Stock confirmation menu: B3 continue, B1 cancel
   (harness.py:163-164). Evidence: ERASE identity from RX bytes, K1 movement during erase
   (phase3.cpp:1127 step 4).
5. Play back again with PLAY (note82); report movement gone and notes still play
   (phase3.cpp:1127 step 5; notes-remain check harness.py:170). Whole lane clears only
   matching type/owner/parameter, notes remain, undo restores; range claim only if range
   evidence proves it (phase3.cpp:866 pass criteria).
6. Range-erase claim gate: Wingman range erase is not automated or claimed until
   parameter/owner/range filtering is proven (harness.py:173-174). No unit range erase is
   claimed from this plan; parameter identity map and type/owner/thinning/special-ID
   evidence stay unknown (phase3.cpp:886).
7. Close/exit: press B1. Expected: returns to prior screen; popup field none 0x3080 if a
   popup was open (prompt FACTS_0.3.32 close=B1->none, none=0x3080).

## 4) Tests

Exist:
- tests/mod/test_main.cpp:1084-1092: add_automation_point x2 + get_automation lists 2 points.
- tests/mod/test_main.cpp:1093-1099: preview_automation_erase counts pointsWouldErase 1
  without deleting, ok && !applied.
- tests/mod/test_main.cpp:1104-1107: erase_automation without confirm refused.
- tests/mod/test_main.cpp:1108-1114: erase with confirm:true removes only in-range point
  (pointsErased 1, pointsRemaining 1), ok && !applied.
- tests/mod/test_main.cpp:1116-1118: erase without param refuses unknown lane.
- tests/mod/test_main.cpp:1119-1124: undo_phase3 restores erased automation model
  (ok && !applied) and exact point count 2.
- tests/mod/test_main.cpp:1258-1281: sidecar round-trip persists automation (add at 1260,
  automation array size 1 after load at 1280-1281).
- companion/mcp-server/test.mjs:197-205: F23 add (automationId >= 1), get 2 points,
  erase without confirm isError, erase with confirm pointsErased 1 / pointsRemaining 1.
- companion/mcp-server/test.mjs:11-12: F23 tools in EXPECTED tool list.
- tools/auto-confirm/harness.py:160-175: group-6 plan; marker + projectCompare sources,
  notes-remain check, "Range erase is not automated or claimed until
  parameter/owner/range filtering is proven" (harness.py:173-174).

Missing:
- phase3_status item 6 status string "model-only" (phase3.cpp:833-837; index.mjs:483):
  not asserted anywhere (test_main.cpp:1029 asserts item 5 knownDocumented only;
  test.mjs has no status assertion).
- clear_automation: model code exists (phase3.cpp:2052-2062) and MCP mock exists
  (index.mjs:761-773), but no behavioural test in test_main.cpp or test.mjs (only in the
  EXPECTED list test.mjs:12).
- preview_automation_erase MCP mock (index.mjs:520-524): only in the EXPECTED list
  (test.mjs:11); no behavioural MCP test (model-side preview is tested,
  test_main.cpp:1093-1099).
- Range erase by type/owner: no code, no test (evidence table rows 3-4).
- Thinning, special IDs, count-in automation gate: no code, no test; plan texts only
  (harness.py:168; phase3.cpp:866,886).
- Unit-side automation route (parameter identity map, unit range erase, undo on unit):
  no code, no test; capture plan section 3 only.

No code changes were made in this piece; no commit; no helper scripts created.
