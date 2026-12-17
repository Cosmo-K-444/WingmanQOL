# Phase 3 review - G7 Page, popup, overlay following (overlay stuck note-repeat/1, kOverlayCommittedOffset, mapOverlayIdentity, offsets/stride/layout/enum/bitmask/pointer/stale default)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes, no
commit. Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY =
code exists with applied:false/mock/model-only status; UNKNOWN = no proof (hardware-unproven
constants/codes cited as repo evidence, never as proof).

Prompt scope (G7_FOLLOW, prompt line 83-86 and section 7, prompt line 215-220):
"fix_overlay_stuck,check[kOverlayCommittedOffset,mapOverlayIdentity,offsets,stride,layout,
enum,bitmask,pointer,stale_default],tests[overlay_none,note_repeat,knob_fx,unknown_id,
invalid_read],project_save_capture=[open_normal_stock_way,leave_3s,close_B1,
record_id_from_0x3080],shift_note_repeat_capture,follow_only_proven[mode,popup,overlay]".
Prompt rule 5 (line 166): overlay - if correct offset cannot be proven, publish unknown/
unproven, stop companion overlay following, write raw capture plan. Prompt rule 6 (line 167):
Project Save - do not invent open combo; normal stock way, leave open 3 seconds, close
B1/back, record popup ID change from 0x3080. Prompt rule 4 (line 165): do not invent
offsets, parameter IDs, button combos, colours, screen names, stock behaviour.

Hardware-proven prompt facts relevant to G7: popup_read=ON, boot clean (prompt:29). Popup
field works: none 0x3080, Time Correct 0x3100, Sample Save 0x30fc, B1 closes to none
(prompt:30,142). Mode field works: sample 0x20a8, sequence 0x20ac, file-load 0x20aa
(prompt:31,143). Overlay capture ON, poll 150ms, value STUCK always note-repeat/1,
trust=NO (prompt:32,144; docs/NEXT-BUILD.md:226 item 109: "overlay always note-repeat/1
before and after NOTE REPEAT - do not trust overlay yet; overlay offset/meaning unproven,
investigate against NOTE REPEAT/KNOB FX screens before companion following uses it").
NOTE REPEAT ch1 note 11 measured; LED TX values 0/1/2/3/6 proven (prompt:34,36,146-147).
SHIFT+NOTE REPEAT not captured (prompt:38,149). Project Save popup not opened (prompt:38,
149; NEXT-BUILD.md:226). Repo lessons: kOverlayCommittedOffset=0x110 stuck note-repeat/1
on hardware, do not trust (project AGENTS.md).

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| Overlay stuck fact (capture ON, poll 150ms, always note-repeat/1, trust NO) | PROVEN | prompt:32 FACTS_0.3.32 overlay; prompt:144 item 4; NEXT-BUILD.md:226 item 109 capture result | Prompt-stated hardware fact. The stuck read itself is proven; it proves nothing about the true overlay field. |
| fix_overlay_stuck / correct overlay offset | UNKNOWN | No correct-offset evidence anywhere in repo; 0x110 constant helper.hpp:245; NEXT-BUILD.md:223 item 106 "mode/overlay/stride constants hardware-unproven"; hardware stuck (prompt:32,144) | Unproven per prompt rule 5 (prompt:166): publish unknown/unproven, stop companion overlay following, raw capture plan in section 3. No offset guessed (prompt:47,165). |
| kOverlayCommittedOffset | UNKNOWN | Constant 0x110 (helper.hpp:245); sole consumer read helper_shim.cpp:909-912; fail-closed on failed read: overlayId stays 0xffffffff (helper_shim.cpp:884), overlayName stays "unknown" (helper_shim.cpp:880,909-912) | Hardware read at 0x110 is stuck at 1 regardless of screen (prompt:32,144), so the value is untrusted, not wrong-by-proof. Do not trust (project AGENTS.md). |
| mapOverlayIdentity + enum 0/1/2 | MODEL-ONLY | Mapping helper.hpp:373-380 (0=none, 1=note-repeat, 2=knob-fx, default unknown); test test_main.cpp:2817-2821; route status "Page following" partial-route, applied false (phase3.cpp:838-845; MCP mirror index.mjs:484) | Enum values are hardware-unproven: the stuck read is always 1 and trust=NO (prompt:32). Fail-closed default "unknown" for any other value. Code is live publish code but the identity semantics have no hardware proof; labelled MODEL-ONLY per route applied:false. |
| Offsets (popup 0xd8, mode 0x80) | PROVEN | Constants helper.hpp:244,246; consumed helper_shim.cpp:886-889; hardware proof prompt:30-31,142-143 (popup and mode fields return correct values) | Prompt-proven field reads through the same captured object. |
| Stride (registry 0x28) | UNKNOWN | Constant helper.hpp:248; consumers helper.hpp:384-390 (popupRegistrySane), helper_shim.cpp:890-894 (regEnd at +8); constant asserted in test test_main.cpp:2806; NEXT-BUILD.md:223 "stride constants hardware-unproven" | No prompt fact proves the stride. Indirectly exercised only as a sanity gate: popupCaptureSane rejects bad registries fail-closed (helper.hpp:393-399; helper_shim.cpp:895-896,913-923). |
| Object layout (hook pointer + field offsets) | PROVEN (popup/mode fields only) | Hook records pointer helper_shim.cpp:641-647; poll reads fields helper_shim.cpp:874,886-896; popup/mode values correct on hardware (prompt:30-31,142-143) | Layout is proven for the popup/mode/registry reads that hardware validated; the overlay field offset inside the layout is unproven (rows 2-4). |

| Enum popup/mode IDs (claimed) | PROVEN | mapPopupIdentity helper.hpp:325-331; mapModeIdentity helper.hpp:343-358; proven IDs prompt:30-31,142-143 (none 0x3080, Time Correct 0x3100, Sample Save 0x30fc; sample 0x20a8, sequence 0x20ac, file-load 0x20aa) | Claimed enums are hardware-proven. Other IDs fail-closed: mapRawPopupIdentity publishes "popup-0xXXXX" honestly, out-of-range "unknown" (helper.hpp:334-341). |
| Project Save popup ID 0x30fb | UNKNOWN | Constant helper.hpp:250; mapPopupIdentity returns "project-save" for it helper.hpp:328; popup never opened (prompt:38,149; NEXT-BUILD.md:226) | Repo constant only, no hardware proof. Record actual ID change from 0x3080 in capture plan section 3 step 5 (prompt:167). |
| Bitmask | UNKNOWN | No bitmask logic anywhere in repo (repo-wide grep for bitmask/bit_mask: no matches) | Nothing to check; no code, no proof. Fail-closed: overlay values outside 0/1/2 already publish "unknown" (helper.hpp:378). No invented bitmask semantics. |
| Pointer (committed popup object pointer route) | PROVEN (produces proven popup/mode values); route is a deviation, default off | Route: record helper_shim.cpp:641-647, poll helper_shim.cpp:864-939; default off helper.hpp:194 (popupRead = false, WINGMAN_HELPER_POPUP_READ=1), armed only with fingerprint match helper.hpp:239-241; "committed-pointer polling is a deviation" phase3.cpp:897; turned on at install per Kramer NEXT-BUILD.md:225 | Hardware proof: popup_read=ON with correct popup/mode fields (prompt:29,142-143). Route stays flagged as deviation; Kramer confirms the exact deviation list before build/install (prompt:59-60,64). |
| Stale default (overlay) | MODEL-ONLY | Defaults: overlayName "unknown" helper_shim.cpp:880, overlayId 0xffffffff helper_shim.cpp:884; service-side default overlay "unknown" state.cpp:557; stale window 5000ms then reset to unknown state.cpp:576-577,591-600; invalid-streak >= 3 drops captured pointer fail-closed helper_shim.cpp:917-923 | Stale/invalid handling is fail-closed and publishes unknown. No hardware proof of overlay staleness behaviour (overlay untrusted, prompt:32,144). Stale popup freshness tested (test_main.cpp:1143); overlay stale reset not tested (section 4). |
| Companion following: mode | PROVEN | Mode IDs proven (prompt:31,143); following code state.cpp:578-590 (mpcMode_, mpcModeId_, modePage -> mpcPage_); mapModeToCompanionPage helper.hpp:359-371; "Kramer hardware-proved Sample and Sequence screens follow" phase3.cpp:841 | Follow only proven mode (prompt:220, 7e). |
| Companion following: popup | PROVEN (claimed IDs) | Popup IDs proven (prompt:30,142); following code state.cpp:581-582 (rawPopup, popupId); claimed popups only, unknown fail-closed (helper.hpp:323-331; RULES popup_read line 108 "claimed_popups_only; unknown fail-closed") | Follow only proven popups. Unclaimed IDs publish honest raw form, never guessed names. |
| Companion following: overlay | UNKNOWN - stop following | Following code currently live: helper_shim.cpp:908-912,925-933 publish -> state.cpp:571,580 mpcOverlay_ -> companion display types.ts:237,586 and App.tsx:64-65 badge; mock mpcOverlay 'none' mock-state.mjs:18, mock.ts:99 | Overlay offset/meaning unproven and stuck (prompt:32,144; NEXT-BUILD.md:226). Prompt rule 5 (prompt:166): publish unknown/unproven and stop companion overlay following. Planned code change (not made in this piece, no code changes): stop publishing/following overlay until capture plan section 3 proves the field; fail-closed overlay "unknown" meanwhile. |

Status counts: PROVEN 7, MODEL-ONLY 2, UNKNOWN 6 (15 table rows).

## 2) Deviation routes (each default-off/fail-closed, labelled unproven, applied:false until hardware proof; Kramer confirms exact list before build/install - prompt DEVIATION line 59-60, rule line 163-164)

1. committed_pointer_polling - popup-read arm route (hook records object pointer, poll
   thread reads fields, helper_shim.cpp:641-647,864-939). Current state: default OFF in
   code (popupRead=false helper.hpp:194), fingerprint-gated (helper.hpp:239-241), opt-in
   only after 0.3.28/0.3.29 startup crashes (helper.hpp:220-237). Declared deviation:
   "committed-pointer polling is a deviation" (phase3.cpp:897); status item 7 applied
   false (phase3.cpp:839). Hardware has now proven popup/mode fields with it on
   (prompt:29,142-143), but the route remains a deviation requiring Kramer confirmation.
2. overlay_publish_and_follow - helper overlay read at 0x110 and companion overlay
   following (helper_shim.cpp:908-912 -> state.cpp:580 -> App.tsx:64-65). Current state:
   code live, but hardware-unproven and stuck (prompt:32,144; NEXT-BUILD.md:223,226).
   Planned route per prompt rule 5 (prompt:166): publish unknown/unproven, STOP companion
   overlay following, raw capture plan (section 3). No code change in this piece; target
   state default-off/fail-closed, applied:false until the capture proves the true field.
3. overlay_offset_change - changing kOverlayCommittedOffset or any field offset.
   Current state: NO change made; no offset guessed (prompt:47,165). Constant stays 0x110
   with unknown label until hardware capture evidence replaces it. Fail-closed.
4. note_repeat_identity_sends - synthetic or guessed NOTE REPEAT / SHIFT+NOTE REPEAT
   identities. Current state: none sent; harness refuses committed-page pointer guessing
   (harness.py:191-192); Note Repeat identity is an explicit unknown claim
   (phase3.cpp:887; harness.py:184). Capture plan only (section 3 steps 6-7).

## 3) Capture plan (G7) - overlay raw capture, Project Save popup, SHIFT+NOTE REPEAT

Context (prompt CAPTURE line 61-63, rule 7 line 254): throwaway project, mod on stock,
remove microSD boots stock easy. No safeguards, no restore gates, no do-not-press
warnings. Controls/screens below are only prompt-proven facts or repo evidence. LED
colours: existing Mirror style only, values 0 off / 1 idle / 2 active / 3 shift
available / 6 shift active (prompt:36,64). No invented buttons/combos/screens
(prompt:47,165). Popup-read route on (prompt:29; install opt-in NEXT-BUILD.md:225).
Record /tmp/wingman-screen-state overlay=/overlayId= lines (helper_shim.cpp:588-589)
and the surface log for every step.

1. NOTE REPEAT overlay: press physical NOTE REPEAT (ch1 note 11 measured, prompt:34)
   once cleanly and release. Expected screen: Note Repeat overlay appears (repo:
   "Knob FX and Note Repeat are overlays", harness.py:179). Expected LED: TX LED for
   button note 11, value 0/1/2 (prompt:36). Record overlay=/overlayId= lines before
   and after the press (helper_shim.cpp:588-589). Close/exit: press B1 -> prior
   screen; popup field none 0x3080 if a popup was open (prompt:30).
2. KNOB FX overlay: open KNOB FX through its already hardware-proven stock screen-
   change route (harness.py:177-178 "KNOB FX ... stock screen changes already
   hardware-proven"). The repo does not name the exact button that opens KNOB FX, so
   none is invented here; use the proven stock route. Expected screen: Knob FX
   overlay (harness.py:179). Record overlay=/overlayId= lines. Close/exit: B1/back
   -> none 0x3080.
3. Time Correct popup: open Time Correct (proven popup ID 0x3100, prompt:30).
   Expected screen: Time Correct; popupId=0x3100 in screen-state. Close/exit: B1 ->
   none 0x3080 (prompt:30).
4. Sample Save popup: open Sample Save (proven popup ID 0x30fc, prompt:30). Expected
   screen: Sample Save; popupId=0x30fc. Close/exit: B1 -> none 0x3080.
5. Project Save (prompt rule 6 line 167, section 7d): open Project Save the normal
   stock way - do not invent a combo. Leave it open 3 seconds. Close with B1/back.
   Record the popup ID change from 0x3080. Repo constant 0x30fb (helper.hpp:250) is
   unverified - record the actually observed ID; UNKNOWN until this capture
   (prompt:38,149).
6. Overlay compare: at every step record screen name, popupId, overlay=/overlayId=
   lines and LED TX values. Compare the overlay lines across the NOTE REPEAT and
   KNOB FX screens to identify the true overlay field (NEXT-BUILD.md:226 "investigate
   against NOTE REPEAT/KNOB FX screens before companion following uses it"). Until
   proven, companion overlay following stays stopped (deviation route 2, section 2).
7. SHIFT+NOTE REPEAT (prompt:38,149 not captured; section 7d): hold physical SHIFT,
   press and release physical NOTE REPEAT (ch1 note 11 measured, prompt:34).
   Expected: record exact screen and LED; SHIFT-function LED values 3 available /
   6 active are proven (prompt:36). Function/identity is unknown until captured
   (phase3.cpp:887 "Note Repeat identity" unknown claim); no screen pre-named. Record
   RX bytes for surface identity (harness.py:184). Close/exit: release SHIFT; if a
   screen opened, B1/back -> none 0x3080.
8. Mode following verify (proven only, prompt:220): switch SAMPLE and SEQ screens via
   their proven stock routes (harness.py:177-178); check companion mpcMode/mpcPage
   follow (state.cpp:578-590; proven mode IDs prompt:31,143). Do not repeat proven
   page tests (phase3.cpp:877).

## 4) Companion following decision (prompt 7e line 220: "Companion following only for proven mode/popup/overlay")

- Mode following: keep. Mode IDs proven (prompt:31,143); following code state.cpp:
  578-590; mapModeToCompanionPage helper.hpp:359-371.
- Popup following: keep for claimed popups only (none/Time Correct/Sample Save proven
  prompt:30,142; Project Save ID unproven until section 3 step 5). Unknown IDs publish
  honest raw form, never guessed names (helper.hpp:334-341).
- Overlay following: STOP per prompt rule 5 (prompt:166) until the capture proves the
  field. Plan only; no code change in this piece (deviation route 2, section 2;
  fail-closed overlay "unknown" meanwhile: state.cpp:557,591-600).
- overlay.badge setting (settings.conf.example:4-5; mod_init.cpp:44-47) is the corner
  badge toggle, unrelated to overlay following; left unchanged.

## 5) Tests

Exist (with locations):
- tests/mod/test_main.cpp:2817-2821: mapOverlayIdentity fail-closed - covers prompt
  tests overlay none (0), note-repeat (1), knob-fx (2), unknown ID (0x9999).
- tests/mod/test_main.cpp:1169-1177: popupCaptureSane rejects zero pointer,
  misaligned pointer, out-of-range popup/mode IDs, registry end<begin, non-stride
  bytes, zero registry - existing invalid-read coverage at capture-sanity level.
- tests/mod/test_main.cpp:1143: committedPopupFresh stale popup state unknown.
- tests/mod/test_main.cpp:2806: registry stride constant 0x28 asserted.
- tests/mod/test_main.cpp:2822-2826: mapRawPopupIdentity claimed/raw/out-of-range.
- tests/mod/test_main.cpp:2892-2897,2905-2919: screen-state sync publishes overlay
  field (overlay=pad-mute -> mpcOverlay "pad-mute").
- tools/auto-confirm/harness.py:176-193: group-7 plan; known routes include "Knob FX
  and Note Repeat are overlays" (harness.py:179); unknown claims include "Note Repeat
  physical surface identity and overlay state" (harness.py:184); "no committed-page
  pointer route is used or guessed" (harness.py:191-192).

Missing:
- Overlay invalid read: no test for the helper_shim.cpp:909 safe-read failure path
  (overlayId stays 0xffffffff helper_shim.cpp:884, overlayName stays "unknown"
  helper_shim.cpp:880). popupSafeRead itself (helper_shim.cpp:624-634) has no test
  in tests/ (grep for popupSafeRead: no matches). Prompt test "invalid_read" is
  therefore partially covered only: popup-level sanity exists, overlay-level absent.
- Overlay stale default: no test for state.cpp:591-600 stale >5000ms reset to
  "unknown"; the sync test covers the fresh case only (test_main.cpp:2905-2907).
- Overlay pointer drop on invalid streak: helper_shim.cpp:917-923 untested.
- Companion overlay-following stop: not implemented (no code changes in this piece);
  no test.
- Note Repeat / SHIFT+NOTE REPEAT identity: no tests; hardware identity unknown
  (phase3.cpp:887); capture plan section 3 steps 1 and 7 only.
- No overlay-field-specific automated check in the harness beyond the group-7 plan
  texts above.

No code changes were made in this piece; no commit; no helper scripts created.
Version bump not needed (no code change; prompt rule 10 line 171: 0.3.33 only if
code changes).