# Phase 3 review - EXTRA finishing (all EXTRA items, prompt 9a-p / WORK EXTRA)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes,
no commit, no version bump. Method: repo evidence only.

Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only;
MODEL-ONLY = code exists with applied:false/mock/model-only status (cited file:line);
UNKNOWN = no proof (no repo evidence).

Prompt scope (E:\OpenCode\wingmanqol-phase3-prompt.txt, EXTRA lines 88-102 and
section 9 lines 227-245): "mirror_led_new_buttons, guarded_synthetic_proof_plan,
knobfx_cycling_map, device_sequence_flash, log_retention, synthetic_pads
[seq_stopped,seq_playing,seq_recording], true_held_shift_repeated_controls,
phase3_exit_checklist, direct_shift_buttons[mirror,inspector,dynamic_page_labels,
measured_only,shared_behaviour], shift_visible_proof[16levels_type,minus_undo,
plus_redo,note_repeat_triplet], synthetic_per_button_proof_isolated,
phase3_status_truth[badges,panel=proven_model_unknown_exact],
second_sequence_naming[PlayingPads_vs_SequenceMode,evidence_choice_documented],
mcp_parity[tool_or_honest_no_tool_reason], follow_unit_table[mode,popup_open,
popup_close,overlay_unknown,mode_change], shift_pad_synthetic_route_or_unknown,
physical_resync[K1,K2,K3,encoder,fader,main_volume->mirror_companion],
settings[defaults,example,upgrade_preservation], capture_plan_update,
auto_confirm_harness_update".

Prompt FACTS_0.3.32 (lines 28-40) used as the only PROVEN source; see also
docs/NEXT-BUILD.md item 109 (line 226) hardware capture of 16 Dec 2026.

## Item-by-item evidence

| # | Item | Status | Evidence (file:line) |
|---|------|--------|----------------------|
| a | Mirror LED wiring for new buttons | PROVEN (mapping) + wiring gap | LED TX mapping hardware pass: LED CC equals button note, values 0 off/1 idle/2 active/3 shift available/6 shift active (NEXT-BUILD.md:226). Gap: new buttons drawn WITHOUT ledCc - RoutingMirror.tsx:754-755 (erase/note_repeat), 790-798 (chop/loop/sixteen_levels/sample_select/tap_tempo), 809-812 (minus/plus/sample_record/seq_record); wired LED path exists at RoutingMirror.tsx:619-623 (btn lights only when ledCc passed). NEXT-BUILD.md:226: "next build can assign Mirror lights from this". |
| b | Guarded synthetic ERASE/SAMPLE RECORD/SEQ RECORD proof plan | MODEL-ONLY (plan) / proof UNKNOWN | Plan exists guarded: phase3.cpp:1057-1059 (ERASE "cancel if prompt opens", SAMPLE RECORD "mic/input muted, back out", SEQ RECORD "tap again to disarm"), exposed via capture_buttons_plan (phase3.cpp:1066-1074). Hardware: guarded synthetic erase/sample_record/seq_record NOT sent, synthetic record/erase still unknown (NEXT-BUILD.md:226; prompt FACTS). appliedRoute false (phase3.cpp:1112). |
| c | KNOB FX repeated-cycling mapping plan | UNKNOWN | knob_fx identity measured ch1 note 0 (helper.hpp:112) but repeated-cycling map not pinned: screen stayed on Latch (PINNING-EVIDENCE-PLAN.md:221). No cycling-map evidence in repo. |
| d1 | Device sequence flash | MODEL-ONLY | Device route not pinned: "device sequence flash not pinned: display takeover route unmeasured; companion flash is interim" (helper.hpp:1316-1317); stub honest test (test_main.cpp:1631); README.md:128-129; PINNING-EVIDENCE-PLAN.md:92. Companion interim flash only: store.ts:286-287 ("Sequence: name", 1600 ms), App.tsx:210, styles.css:320. |
| d2 | Log retention | MODEL-ONLY | Relay retention bounds latest-frame-wins (remote_screen.cpp:971-977, relayPolicy remote_screen.cpp:1133); 90-generation window tests (test_main.cpp:2537, 2575). Code+tests only; no hardware-proof claim. |
| d3 | Synthetic pads SEQ stopped/playing/recording | MODEL-ONLY (plans) / record-state proof UNKNOWN | Plans: phase3.cpp:1123 (item 2: SEQ RECORD, PLAY, tap PAD 1 off-grid, STOP), phase3.cpp:1127 (item 6: K1 record/erase route). Synthetic pads measured ch10 table (helper.hpp:143-144; NEXT-BUILD.md:176 item 68). Hardware: safe batch pass batch-level; record-state guarded NOT sent (NEXT-BUILD.md:226). |
| d4 | True held SHIFT repeated controls | MODEL-ONLY | 0.3.19 true held SHIFT + lease (helper.hpp:66-73); queueButton shift wrap (helper.hpp:1087-1116); lease/heartbeat watchdog (helper.hpp:1185-1191, 1234-1247); tests: repeated button, knob+encoder while held, SHIFT+PAD refused, heartbeat renew (test_main.cpp:1580-1604); companion heartbeat lease (RoutingMirror.tsx:556-575). Hardware unproven for all three 0.3.19 fixes (NEXT-BUILD.md:176 item 68). |
| e | Phase 3 exit proof checklist | UNKNOWN | No "Phase 3 exit checklist" anywhere in repo (grep: no matches). Only MIDI settings checklist exists: state.cpp:1299-1307, server.cpp:414, test_main.cpp:1410/2768. Checklist must be authored; not present. |
| f | Direct SHIFT-function buttons in Mirror + inspector | UNKNOWN | Future enhancement, log only: NEXT-BUILD.md:186 (item 76 "Log only not 0.3.20"), NEXT-BUILD.md:187 (item 77 inspector "Log only"). No code: Mirror prints SHIFT-function sub-labels only (RoutingMirror.tsx:755 TRIPLET, 793 TYPE, 798 METRO, 809 UNDO, 810 REDO) and tap() refuses unmeasured SHIFT combos (RoutingMirror.tsx:584-596). |
| g | SHIFT function visible proof plan | PROVEN (LED level) + partial unknowns | NEXT-BUILD.md:226 (item 109): SHIFT+CHOP NOTE ON, SHIFT+LOOP REVERSE, SHIFT+SAMPLE SELECT Sample Save, SHIFT+TAP TEMPO METRO LED pass; SHIFT+16 LEVELS/MINUS/PLUS identity pass but function result not visible in state; SHIFT+NOTE REPEAT not captured this run (prompt FACTS). Capture route exists: phase3.cpp:1062 ("SHIFT combinations/page functions not yet proven; capture one at a time"). Plan must name expected screen/light/sound per step (prompt 9g). |
| h | Synthetic per-button proof isolated | PROVEN (batch) / isolation UNKNOWN | Synthetic safe batch (minus/plus/chop/loop/sixteen_levels/sample_select/note_repeat/tap_tempo) + MAIN VOLUME CC19 pass batch-level, restored (NEXT-BUILD.md:226; prompt FACTS). Per-button isolation not done: remaining route "synthetic proof of new buttons after install" (phase3.cpp:1100). Per-key synthetic route exists: remote_tap (index.mjs:90). |
| i | Phase 3 status truth badges/panel | MODEL-ONLY + exact-match gap | Panel badges Phase3Panels.tsx:34-43 vs service phase3_status phase3.cpp:812-850: item 3 panel 'partial: MIDI start' vs service 'partial-route'; item 5 panel 'model + browser preview' vs service 'model-only'; item 7 panel 'partial: Sample/Sequence proven' vs service 'partial-route'; item 8 panel 'partial: synthetic hold built' vs service 'partial-route'. Confirm-plan statuses richer still (phase3.cpp:861-868). applied:false routes: phase3.cpp:806 appliedRoute false for items 1,2,4,5,6,7,8; state.cpp:10-12, 34-61. Panel does not match service status strings exactly. |
| j | Second Sequence naming (PlayingPads vs SequenceMode) | UNKNOWN (choice: treat as Sequence) | No PlayingPads/SequenceMode identity evidence anywhere in repo (grep: no matches). Companion names the interim flash "Sequence: <name>" (store.ts:286); device flash not pinned (helper.hpp:1316-1317). Documented choice: companion treats both as Sequence, no guessed name; device-side identity remains unknown. |
| k | MCP parity (tool or honest no-tool reason) | MODEL-ONLY | Every Phase 3 route has an MCP tool: PHASE3_TOOLS index.mjs:132-146 (phase3_status/capture/confirm/confirm_all, capture_pad_bank, capture_buttons_plan, remote_tap, remote_control, pad_bank_hold, get_pad_bank, page tools, F04/F05/F17/F18/F19/F23 tools, undo_phase3, committed-popup tools, midi tools, play/stop/stop_all/trigger_pad/select_sequence/set_bpm). New measured buttons covered by remote_tap (index.mjs:90). Unit mode returns full envelope so applied:false is never hidden (index.mjs:81-83); unit proof pending. |
| l | Follow unit behaviour table (mode/popup/overlay) | MODEL-ONLY | Table reviewed in docs/phase3-review/G7-follow.md. Code: mode IDs sample 0x20a8/sequence 0x20ac/file_load 0x20aa proven (NEXT-BUILD.md:226); popup IDs none 0x3080/time_correct 0x3100/sample_save 0x30fc proven, Project Save not opened (NEXT-BUILD.md:226); overlay always note-repeat/1 before/after NOTE REPEAT - do not trust, fail-closed unknown (NEXT-BUILD.md:226; phase3.cpp:781-783 committedPopup unknown). Companion following applied:false until pinned (index.mjs:96-97). |
| m | SHIFT+PAD synthetic route | UNKNOWN (refusal exists) | General route not proven; no guessed combos (prompt 9m). Refusal code+tests: helper.hpp:1209 (PAD 13 ch10 note 49 can never release SHIFT), helper.hpp:66-73 comment "(2) no stack shift"; RoutingMirror.tsx:609-611 pressPad refuses while SHIFT held / bank held; test_main.cpp:1595-1596 "SHIFT+PAD refused while SHIFT held"; state.cpp:1345 pads 9-16 refused while PAD BANK held. Label: unknown until proven. |
| n | Physical resync proof plan (K1/K2/K3, encoder, fader, MAIN VOLUME) | MODEL-ONLY (routes) / per-control display UNKNOWN | Measured identities: K1 CC16, K2 CC17, K3 CC18, MAIN VOLUME CC19, fader CC20, encoder CC100 relative (helper.hpp:94-98, 134-142); surface snapshot tracks txLeds/ccValues/selectedPad/shiftHeldSurface/cc19Seen (helper.hpp:876-906); helper logs physical surface bytes pass-through (settings.conf.example:33-35). MAIN VOLUME CC19 PROVEN (NEXT-BUILD.md:224-226). Mirror live frame proven (NEXT-BUILD.md:87 item 4) but K1 movement stall logged, diagnosis pending (NEXT-BUILD.md:90 item 7); per-control resync display unproven. |
| o | Settings/defaults/example/upgrade preservation | MODEL-ONLY (config facts) | settings.conf.example header 0.3.32 (line 1); unknown keys preserved, bad lines ignored (line 2); installs preserve existing settings.conf, capture preload defaults ON when key absent (lines 47-48); ask-once/reboot defaults ON when absent, reboot B2 disabled in code (lines 56-60, 69-71); popup_read DEFAULT OFF until hardware proof, explicit true opts in (lines 73-79). No new Phase 3 settings keys added in 0.3.32. |
| p | Capture plan + auto-confirm harness update | MODEL-ONLY | Capture plan marked complete: "11-button + MAIN VOLUME CC19 capture complete 16 Dec 2026; remaining routes listed, no guesses sent" (phase3.cpp:1076-1078); remaining routes phase3.cpp:1096-1102; group plans phase3.cpp:1123-1129. Harness: manual-first contract, no documented-stock retest, rapid marker queue 0.3.25-only (harness.py:4-19); groups 1-8 only (harness.py:620-624); MEASURED_BUTTONS/CONTROLS (harness.py:56-59). Update needed: per-button isolation, LED wiring, SHIFT combos one-at-a-time per NEXT-BUILD.md:226 preference. |

## Deviation routes (default-off / fail-closed / applied:false)

1. Stock-facing responses carry applied:false with a precise per-feature unpinned
   reason; no stock addresses anywhere (state.cpp:10-12, 34-61).
2. Synthetic surface stays OFF unless helper.enabled=true AND
   helper.synthetic_surface=true, then reboot (settings.conf.example:39-46).
3. Reboot B2 disabled in code, any value ignored (settings.conf.example:69-71).
4. Popup read default OFF until hardware proof; claimed popups only; fail-closed
   unknown (settings.conf.example:73-79; phase3.cpp:842-844).
5. Overlay untrusted: committed popup unknown when not fresh/claimed
   (phase3.cpp:781-783; G7-follow.md).
6. SHIFT+PAD refused; no stack shift (helper.hpp:1209, helper.hpp:66-73;
   RoutingMirror.tsx:609-611; test_main.cpp:1595-1596).
7. Unmeasured button identity refused, never guessed (helper.hpp:1097-1099);
   unmeasured SHIFT combos refused by tap() (RoutingMirror.tsx:584-596).
8. Device sequence flash not pinned: companion interim only, flagged
   (helper.hpp:1316-1317; README.md:128-129).
9. Metronome click monitor-only, kept out of recordings, not applied
   (state.cpp:1477; phase3.cpp:44, 626-629).
10. PAD BANK held: pads 9-16 refused, nothing sent (state.cpp:1345).
11. phase3_status appliedRoute false for every model-only/partial item
    (phase3.cpp:812-850).

## Capture plan (consolidated; controls/screens only from prompt/repo evidence)

Physical steps, one consolidated run (NEXT-BUILD.md:226 preference: exact button/
knob, expected screen, how to close/exit, what not to press; throwaway project
always; no safeguard friction questions):

1. MINUS (-), PLUS (+), CHOP, LOOP, 16 LEVELS, SAMPLE SELECT, NOTE REPEAT,
   TAP TEMPO: tap once each, playback stopped, throwaway sequence
   (phase3.cpp:1049-1056). Expected: screen change / LED state per button;
   LED TX values 0/1/2/3/6 (NEXT-BUILD.md:226). Exit: none needed; do not
   press PLAY/MUTE/ERASE/record (phase3.cpp:867).
2. ERASE (guarded): throwaway empty sequence only, tap once, cancel if prompt
   opens (phase3.cpp:1057).
3. SAMPLE RECORD (guarded): stopped, throwaway project, input muted, tap once
   then back out (phase3.cpp:1058).
4. SEQ RECORD (guarded): stopped, throwaway project, tap once to inspect
   note/LED then tap again to disarm (phase3.cpp:1059).
5. SHIFT combos, one at a time (phase3.cpp:1062): SHIFT+CHOP (expected NOTE ON),
   SHIFT+LOOP (REVERSE), SHIFT+SAMPLE SELECT (Sample Save popup 0x30fc, close
   with B1 to none 0x3080), SHIFT+TAP TEMPO (METRO LED), SHIFT+16 LEVELS
   (expected TYPE), SHIFT+MINUS (expected UNDO), SHIFT+PLUS (expected REDO),
   SHIFT+NOTE REPEAT (expected TRIPLET overlay; NOT_CAPTURED on 16 Dec run -
   capture first, function result not visible in state). Screen names from
   NEXT-BUILD.md:226 and RoutingMirror.tsx:755/793/798/809-810 sub-labels.
6. K1 turn slowly: CC16 values in surface log (phase3.cpp:1127); K1 stall
   diagnosis still pending (NEXT-BUILD.md:90 item 7).
7. REC GAIN turn: generic unknown-CC snapshot if it sends CC (phase3.cpp:1061;
   16 Dec run: no surface CC, analogue-only - NEXT-BUILD.md:226).
8. Synthetic per-button isolation after install: one remote_tap per measured
   key (index.mjs:90), report screen/LED effect per button, not batch-level
   only (phase3.cpp:1100).

## Tests

Existing:
- True held SHIFT: repeated button, knob+encoder while held, SHIFT+PAD refused,
  heartbeat renew/release watchdog (test_main.cpp:1580-1604).
- Device flash stub honest (test_main.cpp:1631).
- Relay retention 90-generation window (test_main.cpp:2537, 2575).
- MIDI settings checklist (test_main.cpp:1410, 2768; state.cpp:1299-1307).

Missing (no test found):
- Per-button synthetic isolation (one button at a time, screen/LED effect).
- Mirror LED wiring for new buttons (no ledCc assertions exist yet).
- Physical resync per-control display update (K1/K2/K3/encoder/fader/MAIN VOLUME).
- KNOB FX repeated-cycling map (not pinned at all).
- Phase 3 exit checklist (not authored).

## Closing

No code changes in this piece; no commit; no version bump. Errors: none.
