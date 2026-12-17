# Phase 3 review - G5 Metronome and count-in (click route USB/line/headphone/browser/Audinaut/recorded take, count-in record scope, longer count-in, global metronome)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes, no commit.
Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY = code
exists with applied:false/mock/model-only status; UNKNOWN = no repo evidence.

Prompt scope (G5_METRO, prompt line 77-80 and section 5, prompt line 202-207): "click_route
[usb,line,headphone,browser,audinaut,recorded_take], countin_record_scope, longer_countin,
global_metronome, capture=[click_only, metro_state_known, notes_muted_empty_separated,
measure_usb_transient_recorded, ear_judge_only_unseparable], deviation_flag[longer_countin,
click_injection, reroute]". Prompt line 205: "Count-in recording scope, longer
count-in/global metronome are claimed; implement only if route proven, else fail-closed
unknown." Prompt rule 8 (line 169) fixes the capture design: "Click routing: capture plan
must specify click-only setup, metronome state known, sequence notes muted/empty/separated,
I measure USB transients/recorded take, and I judge line/headphone/browser/Audinaut
audibility only where automation cannot separate."

Hardware-proven prompt facts relevant to G5: TAP TEMPO ch1 note53, SEQ RECORD ch1 note80,
SAMPLE RECORD ch1 note73 measured (prompt FACTS_0.3.32 line 34; also prompt line 146 and
section 5a line 203 "TAP TEMPO and record buttons measured"); LED TX mapping values 0/1/2/3/6
(prompt line 36); close B1->none 0x3080 (prompt line 30). The repo record
docs/NEXT-BUILD.md:226 (item 109, 0.3.32 consolidated hardware run) logs "SHIFT+TAP TEMPO
METRO LED pass"; that is a repo log of a hardware run, not a hardware-proven prompt fact, so
it is not treated as PROVEN (lesson 30). It is cited as repo evidence only.

The metronome schedule model itself (buildMetronomeSchedule: count-in bars first, kick odd
beats, snare even; monitor-only) is model data: mod/src/phase3.cpp:201-225,
mod/include/wingman/wingman.hpp:492-507, companion/mcp-server/index.mjs:210-225,
shared/protocol.md:330-349 ("Audible click on the unit is unpinned: schedule is model data,
applied: false", protocol.md:348-349). kF19Reason: "F19 model only: stock metronome/click
dispatch hook unpinned, no hardware evidence yet; click schedule is model data and is
monitor-only, kept out of recordings; not applied to unit" (mod/src/phase3.cpp:41-44).

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| TAP TEMPO / record buttons measured | PROVEN | prompt FACTS_0.3.32 buttons_ch1: TAPTEMPO53, SEQREC80, SAMPLEREC73 (prompt:34; also prompt:146, 203a) | Button identities only. Does not prove any unit click route. |
| click route USB | UNKNOWN | No unit-side click routing code anywhere. Plan texts only: "Click output names/routing and presence in USB/line/headphone/browser/Audinaut/recorded take" (mod/src/phase3.cpp:885); harness unknownClaims (tools/auto-confirm/harness.py:150-151); routing refused to monitor-only (mod/src/state.cpp:1509-1514) | Fail-closed unknown; capture plan section 3 measures USB transients on unit. |
| click route line | UNKNOWN | Plan texts only (phase3.cpp:885; harness.py:150-151); recordingNote "Click is monitor-only by design and must stay out of USB/line recordings" (phase3.cpp:277-280); no routing code | Fail-closed unknown; ear/measure per prompt line 169. |
| click route headphone | UNKNOWN | Plan texts only (phase3.cpp:885; harness.py:150-151,155-156 "Headphone/line/browser/Audinaut audibility judgement only"); no code | Fail-closed unknown; ear judge only where automation cannot separate. |
| click route browser | MODEL-ONLY | Companion mock-only browser audio: companion/src/App.tsx:176-179 (gated mode === 'mock'), companion/src/audio.ts:12 metronomeClick (kick odd/snare even), audio.ts:48-57 previewMetronomeSchedule; panel text "monitor-only ... not offered until the click path is pinned on hardware" (companion/src/components/Phase3Panels.tsx:373-379) | Browser sound is companion mock preview, not unit audio. Status item 5 model-only applied:false (phase3.cpp:829-832). |
| click route Audinaut | UNKNOWN | Plan texts only (phase3.cpp:885; harness.py:150-151,155-156); no code | Fail-closed unknown; ear judge only per prompt line 169. |
| click route recorded take | MODEL-ONLY | Guard only: excludeFromRecordings default true (wingman.hpp:593); refusals for non-monitor-only routing and inclusion (state.cpp:1509-1519; phase3.cpp:624-629); recordingNote "routing it into a recording is not offered until the click path is pinned on hardware" (phase3.cpp:277-280); protocol.md:345-349 | Unit-side click-in-recording unproven -> fail-closed. Transient/recorded-take measurement is capture plan section 3 step 6. |
| count-in record scope (RecordEventsInCountIn notes+automation) | UNKNOWN | Explicit unknown claim (phase3.cpp:885; harness.py:152 "RecordEventsInCountIn scope for notes and automation"); failCriteria "RecordEvents scope ... missing" (phase3.cpp:865); no code and no RecordEvents route in repo | Fail-closed unknown. |
| longer count-in (2 bars) | MODEL-ONLY | Model accepts countInBars 0-2 (state.cpp:1503-1508; phase3.cpp:612-615); UI offers Off/1 bar/2 bars (Phase3Panels.tsx:355-361); default 1 bar (wingman.hpp:586; companion/src/types.ts:315-319); status item 5 model-only applied:false (phase3.cpp:829-832); "count-in is one bar, no two-bar stock setting" (harness.py:146-147); "two-bar count-in is not stock and must not be claimed" (phase3.cpp:865); deferred (docs/NEXT-BUILD.md:218 item 101) | Deviation flag section 2 item 1. Stock claim is one bar only. |
| global metronome | MODEL-ONLY | metronomeGlobal_ default true, sources pads/sequence/song (wingman.hpp:588-591); triggers: sequence play (state.cpp:1094-1114), pad trigger (state.cpp:1375-1394), song play (phase3.cpp:1753-1763); set_metronome reason "F19 model only ... not applied to unit" (state.cpp:1474-1477); metronomeToJson applied:false (phase3.cpp:282-283); MCP mock set_metronome (index.mjs:344-353) and status model-only (index.mjs:482) | Claimed behaviour (prompt:162) but a claim is not proof (lesson 30). Unit route unproven -> fail-closed. |

Status counts: PROVEN 1, MODEL-ONLY 4, UNKNOWN 5 (10 table rows).

## 2) Deviation flags - longer_countin, click_injection, reroute

Prompt deviation_flag[longer_countin, click_injection, reroute] (prompt line 80). Each
deviation route is default-off or fail-closed, labelled unproven, applied:false until
hardware proof; Kramer confirms the exact list before build/install (prompt DEVIATION
line 59-60; docs/NEXT-BUILD.md:218 item 101 defers "longer count-in/global/click injection"
explicitly).

1. longer_countin - two-bar count-in on the unit.
   Current state: NO unit-side longer count-in code exists. Model-side only: countInBars
   0-2 accepted (state.cpp:1503-1508; phase3.cpp:612-615) and companion UI offers 2 bars
   (Phase3Panels.tsx:355-361), but status item 5 is model-only applied:false
   (phase3.cpp:829-832); stock is one bar ("count-in is one bar, no two-bar stock
   setting", harness.py:146-147; Akai manual citation "one-bar count-in", phase3.cpp:875);
   "two-bar count-in is not stock and must not be claimed" (phase3.cpp:865); harness
   "Longer/global click is a Wingman deviation, not stock, and is not sent"
   (harness.py:157-158). Default is 1 bar (wingman.hpp:586). Fail-closed.
2. click_injection - injecting the click into a unit recording.
   Current state: NO injection code exists anywhere in the repo. Routing field accepts
   only "monitor-only", anything else refused (state.cpp:1509-1514; phase3.cpp:624-626);
   excludeFromRecordings=false refused (state.cpp:1515-1519; phase3.cpp:627-629);
   recordingNote: "routing it into a recording is not offered until the click path is
   pinned on hardware" (phase3.cpp:277-280). Default-off/fail-closed, applied:false.
3. reroute - unit-side click reroute (USB/line/headphone/browser/Audinaut output choice).
   Current state: NO unit-side reroute code exists. metronomeRouting_ default
   "monitor-only" (wingman.hpp:592); any other routing refused (state.cpp:1509-1514;
   phase3.cpp:624-626); "Audible click on the unit is unpinned: schedule is model data,
   applied: false" (protocol.md:348-349). Output names/routing stay unknown
   (phase3.cpp:885). Default-off/fail-closed, applied:false.

No other G5 deviation routes exist in this piece; no code changes were made.

## 3) Capture plan (G5) - click-only, metronome state known

Context (prompt CAPTURE line 61-63, rule 7 line 254): throwaway project, mod on stock,
remove microSD boots stock easy. No safeguards, restore gates or do-not-press warnings.
Controls/screens below are only prompt-proven facts or repo plan evidence
(mod/src/phase3.cpp:1126 item 5, tools/auto-confirm/harness.py:145-159,
companion/src/components/Phase3Panels.tsx:38,50). LED colour = existing Mirror style only
(prompt LED_COLOUR line 64). No invented buttons/knobs/screens.

1. Companion: Phase 3 status panel, item 5 "Metronome and count-in", "Capture" button
   (Phase3Panels.tsx:38,50). Marker only; sends no control and guesses no identity
   (phase3.cpp:1118-1133).
2. Click-only setup: throwaway sequence with notes muted/empty/separated (prompt line
   169 "sequence notes muted/empty/separated"). Report the screen exactly. Sequence-mode
   field proven value 0x20ac (prompt FACTS_0.3.32 mode).
3. Metronome state known: enable stock click/count-in exactly as labelled in settings/
   screen, count-in 1 bar, report screen (phase3.cpp:1126 step 2). Stock labelled
   controls only: SHIFT+TAP TEMPO cycles METRO Off/On/Record, SHIFT+PAD4 count-in toggle
   (Akai manual citation phase3.cpp:875; harness.py:146-147). TAP TEMPO ch1 note53
   measured (prompt:34). Report LED state: LED TX values 0 off, 1 idle, 2 active,
   3 SHIFT-available, 6 SHIFT-active (prompt:36).
4. PLAY (ch1 note82, repo mapping index.mjs:508). Report click beats and count-in bars
   vs BPM (phase3.cpp:1126 step 3). Click timing measured from USB capture
   (harness.py:153-154 "WAV click timing").
5. Repeat with count-in 2 bars; report (phase3.cpp:1126 step 4). Two bars is not stock
   and must not be claimed (phase3.cpp:865).
6. Recorded take + transients: record a throwaway USB/line take with SEQ RECORD (ch1
   note80 measured, prompt:34) while the click plays, play the take back, report click
   present or absent (phase3.cpp:1126 step 5). Measure USB transients and the recorded
   take (prompt line 169 "I measure USB transients/recorded take"); judge line/
   headphone/browser/Audinaut audibility by ear only where automation cannot separate
   (prompt line 169; harness.py:155-156).
7. STOP (ch1 note81, repo mapping index.mjs:508).
8. Close/exit: press B1. Expected: returns to prior screen; popup field none 0x3080 if
   a popup was open (prompt FACTS_0.3.32 close=B1->none, none=0x3080).

No unit click is claimed until heard and absent from the recording (phase3.cpp:1126
evidence: "No unit click claimed until heard and absent from recording").

## 4) Tests

Exist:
- tests/mod/test_main.cpp:879-896: buildMetronomeSchedule pure model - 2 count-in + 1 bar
  = 12 clicks (882), count-in bars -2..-1 kick-first (883-885), playback bar 0 at 4.0 s
  for 120 BPM (889-891), 1 bar = 8 clicks (892-893), 0 = 4 (894-895), bad bpm empty
  (896).
- tests/mod/test_main.cpp:1055-1073: set_metronome model-only accepted; refusals for
  non-monitor-only routing, excludeFromRecordings=false and countInBars=3 (1062-1067);
  get_metronome_schedule count-in + bar + excluded from recordings (1068-1073).
- tests/mod/test_main.cpp:1076-1081: pad trigger carries metronomeTrigger "pad" and
  metronomeSchedule.
- tests/mod/test_main.cpp:1029: phase3_status item 5 knownDocumented contains SHIFT+PAD4
  and doNotRetestDocumented true.
- tests/mod/test_main.cpp:1258-1281: sidecar round-trip restores metronome on and
  countInBars 2.
- companion/mcp-server/test.mjs:186-195: F19 schedule 12 events, kick/snare alternation,
  excludeFromRecordings true, recordingNote matches /out of/.
- companion/mcp-server/test.mjs:172-174: play_song carries metronomeSchedule (MCP mock).
- tools/auto-confirm/harness.py:145-159: group-5 plan; markers + audio/projectCompare
  sources only, no automated unit click route.

Missing:
- phase3_status item 5 status string "model-only" (phase3.cpp:829-832; index.mjs:482):
  not asserted anywhere (test_main.cpp:1029 asserts knownDocumented/doNotRetest only;
  test.mjs has no status assertion).
- Unit-side sequence trigger schedule (state.cpp:1094-1114) and song trigger
  (phase3.cpp:1753-1763): no tests/mod test (only pad trigger test_main.cpp:1076-1081;
  MCP mock song covered by test.mjs:174).
- MCP set_metronome (index.mjs:344-353): appears only in the EXPECTED tool list
  (test.mjs:7); no behavioural MCP test calls it.
- Unit-side click routing/transients (USB/line/headphone/browser/Audinaut/recorded
  take): no code, no test; capture plan only (section 3).
- RecordEventsInCountIn scope: no code, no test (phase3.cpp:885; harness.py:152).
- Unit click sound: no unit-side click code (kF19Reason phase3.cpp:41-44), no test;
  status item 5 stays model-only until the section 3 capture run.
