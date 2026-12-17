# Phase 3 review - G8 PAD BANK (disconnect-during-hold watchdog, every-page bank choice, release/watchdog timing tests)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes, no
commit. Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY =
code exists with applied:false/mock/model-only status; UNKNOWN = no proof (hardware-unproven
constants/codes cited as repo evidence, never as proof).

Prompt scope (G8_PADBANK, prompt line 87 and section 8, prompt line 222-225):
"G8_PADBANK{disconnect_watchdog,every_page_choice,release_watchdog_timing_tests}" and
"8. Group 8 PAD BANK: a. Mostly proven. b. Disconnect-during-hold watchdog and every-page
bank choice are claimed; implement only if proven, else fail-closed unknown. c. Tests for
release/watchdog timing." Prompt CLAIMED (prompt:52) includes pad_bank_every_page and
disconnect_watchdog; rule 1 (prompt:162) lists both as claimed. DEVIATION (prompt:59-60):
default off or fail-closed, label unproven, applied:false until hardware proof.

Hardware-proven prompt facts relevant to G8 (FACTS_0.3.32 pad_bank, prompt:39):
pad_bank{tap_cycle=PASS,held_direct=PASS,synthetic=PASS,led_truth=PASS,lag_fix=PASS};
plain English item 10 (prompt:150): "PAD BANK tap cycle, held direct bank choice, synthetic
bank choice, bank LED truth, lag fix proven." These five are the PROVEN rows below. The
disconnect watchdog and every-page choice are NOT in the pad_bank proof list; they stay
UNKNOWN per section 8b. Repo lesson: PAD BANK measured ch1 note 35 (helper.hpp:104;
harness.py:198); bank-letter LEDs stock TX controllers 57-64 A-H (helper.hpp:105).
NEXT-BUILD.md:183 item 73 "0.3.19 SHIFT disconnect watchdog PASS" is the SHIFT watchdog,
not PAD BANK - do not conflate.

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| Tap cycle (physical PAD BANK tap cycles banks) | PROVEN | prompt:39 FACTS pad_bank tap_cycle=PASS; prompt:150 item 10 | Prompt hardware fact. Repo: Mirror button aria-label "tap alone cycles" (RoutingMirror.tsx:742); harness known list (harness.py:195). |
| Held direct bank choice (stock hold PAD BANK + pads 1-8 jumps A-H, commits on pad press) | PROVEN | prompt:39 held_direct=PASS; prompt:150 | Repo: phase3.cpp:848-849 "stock held PAD BANK + pads 1-8 jumps A-H, bank commits on pad press"; identity string state.cpp:440; harness.py:195-196. Pads 9-16 refused (state.cpp:1344-1345; helper.hpp:1283-1284). |
| Synthetic bank choice | PROVEN (prompt fact); repo route MODEL-ONLY | prompt:39 synthetic=PASS; prompt:150 | Repo route: helper.hpp:1260-1270 (down/up/heartbeat), helper.hpp:1275-1296 (settle 400ms helper.hpp:1259,1285-1286; pads 9-16 refused helper.hpp:1283-1284); service state.cpp:1344-1374 with applied:false (state.cpp:1363) "hardware verify pending" (state.cpp:1367); MCP mock only (index.mjs:518); phase3.cpp:846-847 "partial-route" applied false. NEXT-BUILD.md:217 item 100 (0.3.25) listed group 8 unknown until unit evidence; prompt:39 is the later 0.3.32 hardware proof. Code alone is not proof (lesson 27). |
| Bank LED truth (stock TX CC 57-64 A-H, value >0 on) | PROVEN | prompt:39 led_truth=PASS; prompt:150 | Repo: kBankLetterFirstCc=57 (helper.hpp:105); observe-only parse helper.hpp:1423-1430 ("bank=X" tag); /tmp state file readPadBankLetter state.cpp:91-95; publish state.cpp:437-441; get_pad_bank state.cpp:1322-1325 ("unknown until stock sends one"); test test_main.cpp:1626-1629 (CC 0x39=57 off, 0x3d=61 on -> E); NEXT-BUILD.md:212 item 97. |
| Lag fix (companion 250ms bank poll) | PROVEN | prompt:39 lag_fix=PASS; prompt:150 | Repo: store.ts:1070-1095 (250ms get_pad_bank poll; comment: old 5s full-state poll caused screen lag); NEXT-BUILD.md:217 item 100 ("API truth was ~73ms"). Harness measures API-side lag only; screen lag stays Kramer-reported, harness.py:549-556 "screenLag" unknown (test test_harness.py:227). |
| Disconnect-during-hold watchdog | UNKNOWN (claimed) | Claim: prompt:52 disconnect_watchdog; prompt:162 rule 1; section 8b prompt:224. Not in FACTS_0.3.32 pad_bank proof (prompt:39). Code route MODEL-ONLY: tick release on lease/heartbeat expiry helper.hpp:1195-1198; watchdogTick helper.hpp:1323-1326; log helper_shim.cpp:313; service reason "lease watchdog armed; hardware verify pending" state.cpp:1332; applied:false state.cpp:1321; phase3.cpp:847. Repo itself lists it as unknown claim (phase3.cpp:888; harness.py:201-202 "only if Kramer chooses that test"). | Section 8b: claimed, implement only if proven, else fail-closed unknown. Lease 2500ms (helper.hpp:1258); heartbeat renewal helper.hpp:1269; companion hold sends heartbeat every 1s and releases on pagehide/visibility/unmount (RoutingMirror.tsx:577-581). No hardware proof in prompt. |
| Every-page bank choice | UNKNOWN (claimed) | Claim: prompt:52 pad_bank_every_page; prompt:162; section 8b prompt:224; NEXT-BUILD.md:171 item 63 (Kramer enhancement request "PAD BANK + pad 1-8 chooses bank on every page", "Log only no build"). No repo code implements every-page beyond the base bank choice; repo treats it as conditional claim (phase3.cpp:888 "every-page claim if made"; harness.py:203-204 "only if Wingman claims every-page behaviour"). | Fail-closed: nothing implemented, nothing armed, no page-specific code exists. If implemented later it is a deviation (prompt:162-163). |
| Release/watchdog timing tests | UNKNOWN (hardware timing) | Tests exist and are listed in section 4 with locations. Hardware unit timing unproven: phase3.cpp:888 "Companion indicator lag fix, physical tap timing, disconnect watchdog" unknown claim; phase3.cpp:868 unknown criteria "Synthetic timing/watchdog/indicator evidence missing until hardware proof". | Prompt section 8c asks for tests; existing coverage and gaps in section 4. Capture plan section 3 steps 2-3 for unit timing. |
| SHIFT+PAD BANK | UNKNOWN + repo inconsistency | harness.py:196 known list says "SHIFT+PAD BANK moves to previous bank" - no proof source in repo. Helper refuses: helper.hpp:1265 "SHIFT+PAD BANK not measured; refusing to guess"; service refuses trigger_pad shift (state.cpp:1339-1343); harness refuses (test_harness.py:88). No prompt fact (prompt:34 measured-button list has no SHIFT+PAD BANK; prompt:38 pattern: unmeasured combos NOT_CAPTURED). | Fail-closed refusal is correct. The harness known-list text is unevidenced - flagged only; no change in this review piece (no code/doc edits outside this file). |

Status counts: PROVEN 5, MODEL-ONLY 0 (embedded in rows 3 and 6 notes), UNKNOWN 4 (9 rows).

## 2) Deviation routes (each default-off/fail-closed, labelled unproven, applied:false until hardware proof; Kramer confirms the exact list before build/install - prompt DEVIATION line 59-60, rules line 162-164)

1. synthetic_pad_bank_hold - synthetic PAD BANK hold/lease route (helper.hpp:1258-1270,
   helper.hpp:1283-1296). Current state: default OFF - settings.conf.example:52
   helper.synthetic_surface=false (helper.hpp:178 default false; env arming helper.cpp:28);
   gate helper.hpp:1072-1081 requires enabled + fingerprint + surface flag + fresh
   companion heartbeat; service applied:false (state.cpp:1321) with "hardware verify
   pending" (state.cpp:1332,1367); MCP mock only (index.mjs:518); phase3.cpp:846-847
   "partial-route" applied false. Deviations log NEXT-BUILD.md:217 item 100: "synthetic
   PAD BANK ... require confirmation". Underlying stock behaviour is proven (prompt:39);
   the route stays a deviation until Kramer confirms the exact list.
2. bank_led_state_file - device bank letter from stock TX bank LEDs via /tmp state file
   (helper.hpp:1406-1430 observe-only parse; state.cpp:91-95; publish state.cpp:437-441;
   get_pad_bank state.cpp:1322-1325). Current state: read-only observe, no setting sent;
   fail-closed "unknown" until a stock bank LED is seen (state.cpp:439,1324). Passive
   surface parsing stays ungated (prompt:107 RULES; NEXT-BUILD.md:223 "Always-on passive
   surface parsing approved by Kramer"). Deviations log NEXT-BUILD.md:217 item 100:
   "bank LED /tmp state ... require confirmation".
3. disconnect_watchdog_hardware_test - test-only item, no code change needed (route 1's
   watchdog code already exists, helper.hpp:1195-1198). Gated "only if Kramer chooses
   that test" (harness.py:201-202). Verdict stays UNKNOWN until the capture plan
   section 3 step 3 records the result.
4. every_page_bank_choice - no code exists in repo; nothing to arm. Fail-closed UNKNOWN
   (row 7). Any future implementation is a deviation: default-off/fail-closed, labelled
   unproven, applied:false (prompt:162-163).

## 3) Capture plan (G8) - release/watchdog timing, disconnect watchdog, every-page

Context (prompt CAPTURE line 61-63, rule 7 line 254): throwaway project, mod runs on
stock, remove microSD and boot stock easily. No safeguards, no restore gates, no
do-not-press warnings. Controls below are prompt-proven facts or repo evidence only:
physical PAD BANK (measured ch1 note 35, helper.hpp:104; harness.py:198), pads 1-8
(bank choice; 9-16 refused, state.cpp:1344-1345), SAMPLE/SEQ page routes (mode IDs
prompt:31,143; harness.py:177-178), B1 (popup close to none 0x3080, prompt:30),
companion Mirror PAD BANK hold button (RoutingMirror.tsx:741-747), companion pads
(RoutingMirror.tsx:610-614), "Check device bank" button (Phase3Panels.tsx:55).
Expected light: bank-letter LEDs stock TX CC 57-64 (helper.hpp:105); LED values
0 off / 1 idle / 2 active / 3 shift available / 6 shift active (prompt:36,64); Mirror
LED style existing only (prompt:64). Bank choice changes bank only - no sound or screen
change claimed in repo evidence (phase3.cpp:849 "bank commits on pad press";
phase3.cpp:868 pass criteria "bank change only"; state.cpp:1367 "screen/selection
unchanged"). Cleanup sends pad_bank_hold up + stop once (harness.py:434-444).

1. Lag poll tap (harness plan harness.py:206-211): start get_pad_bank polling
   (harness.py:549-556), tap physical PAD BANK once when polling starts. Report when
   the companion indicator changes on screen (Mirror bank letters RoutingMirror.tsx:665,
   741-747) and whether it matches the MPC bank lights (prompt:39 led_truth proven).
   API-side lag is measured by the harness; screen lag is this report only
   (harness.py:552-556). Close/exit: none needed.
2. Release/watchdog timing (unknown claim phase3.cpp:888; section 8c; needs deviation
   route 1 confirmed): companion Mirror - hold PAD BANK button, tap companion PAD5,
   release PAD BANK (phase3.cpp:850 plan). Report bank/screen/pad lights/indicator
   (phase3.cpp:868). Expected: bank E commits on pad press (state.cpp:1374 bank = A+pad-1),
   indicator matches MPC. Record timestamps against: settle window 400ms helper
   (helper.hpp:1285-1286) vs Mirror 450ms wait (RoutingMirror.tsx:612); release order
   pad before PAD BANK (helper.hpp:1270; test test_main.cpp:1620-1621); lease 2500ms
   (helper.hpp:1258). Then hold PAD BANK again with no heartbeat for >2.5s: expected
   watchdog release (helper.hpp:1195-1196) and log line "pad-bank watchdog released
   PAD BANK" (helper_shim.cpp:313). Close/exit: release PAD BANK; cleanup step above.
3. Disconnect-during-hold watchdog (unknown claim; only if Kramer chooses this test,
   harness.py:201-202): during a synthetic PAD BANK hold (step 2), disconnect/close the
   companion. Report the PAD BANK light and bank after. Expected if the watchdog works:
   release queued on heartbeat expiry (helper.hpp:1195), watchdog log line
   (helper_shim.cpp:313), no stuck held PAD BANK (fail criterion phase3.cpp:868 "stuck
   held PAD BANK, or release cycles again"). Verdict stays UNKNOWN until this capture.
4. Every-page claim (only if Wingman claims every-page behaviour, harness.py:203-204;
   no repo code - UNKNOWN): switch between SAMPLE and SEQ pages via their proven stock
   routes (prompt:31,143; harness.py:177-178). On each page do a held bank choice
   (physical hold PAD BANK + tap pad 1-8, prompt:39 held_direct proven). Report bank
   chosen on each page. No invented screen names. Close/exit: return to the original
   page via the proven route; no popup involved (B1 not applicable).

## 4) Tests (prompt section 8c: "Tests for release/watchdog timing")

Exist (with locations):
- tests/mod/test_main.cpp:1614-1629: PAD BANK helper timing block - down held lease +
  bytes 90 23 7f (1615-1616); pad before 400ms settle refused (1617); held PAD BANK +
  PAD5 ch10 note 40 queued (1618-1619); PAD BANK up waits pad release, order pad
  before PAD BANK (1620-1621); held PAD BANK pad9 refused (1622-1623); lease-expiry
  watchdog releases (1624-1625); bank LED truth E (1626-1629).
- tests/mod/test_main.cpp:1034-1038: service pad_bank_hold down confirmed trigger;
  trigger_pad bankChoice pad5=E; bankChoice pad9 refused.
- tests/mod/test_main.cpp:1008-1011: capture_pad_bank marker identity measured.
- tests/mod/test_main.cpp:2877,2886-2887,2909: bank letter synced from state file
  (WINGMAN_PAD_BANK_STATE_PATH, letter C).
- tests/mod/test_main.cpp:1632-1641: generic held-press watchdog expiry release (B2)
  and watchdogTick idle no-op - adjacent coverage, not padBank-specific.
- tools/auto-confirm/tests/test_harness.py:85-91: refusals (pad9 bankChoice, SHIFT+PAD,
  confirm item 9); 150-175: consolidated run sends no pad_bank_hold down, cleanup up+
  stop once, verdicts unknown; 215-232: lag polling baseline/changedTo/apiLag measured,
  screenLag unknown; 234-245: no change within timeout is unknown not fail, cleanup
  still attempted.
- tools/auto-confirm/harness.py:194-215: group-8 plan (known vs unknown claims);
  250-266: command validation; 434-444: cleanup; 532-579: lag polling.

Missing:
- queuePadBankHeartbeat lease renewal (helper.hpp:1269): no test anywhere in tests/
  (grep queuePadBankHeartbeat: no matches outside helper.hpp).
- PAD BANK heartbeat-expiry release path (helper.hpp:1195 !heartbeatFresh branch, the
  disconnect case): no padBank-specific test; only lease expiry is tested
  (test_main.cpp:1624-1625). The generic held-press expiry (test_main.cpp:1632-1641)
  and SHIFT lease (1602-1607) do not cover padBankUpPending or padBankHeld.
- padBankUpPending release ordering when triggered by watchdog/heartbeat expiry
  (helper.hpp:1197,1200,1219): untested; the ordering test (1620-1621) exercises only
  the normal pad-release path.
- SHIFT+PAD BANK refusal at helper level (helper.hpp:1265): no test (grep in tests/:
  no matches); service-level shift refusal is tested only via harness validation
  (test_harness.py:88).
- Companion padBankHold effect (store.ts:159-166) and Mirror hold lifecycle
  (RoutingMirror.tsx:577-581,610-614): no unit tests found in companion/ (grep
  padBankHold in companion test files: no matches; companion coverage is build-level
  per NEXT-BUILD.md:217 "companion+mockup").
- Hardware unit release/watchdog timing: unproven; capture plan section 3 steps 2-3
  only.

No code changes were made in this piece; no commit; no helper scripts created.
Version bump not needed (no code change; prompt line 171: 0.3.33 only if code changes).


