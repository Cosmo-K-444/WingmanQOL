# Phase 3 review - G3 Sequences and Song (companion truth, HLD exit, beyond-16, convert undo)
> 0.3.34 note: historical 0.3.32 review record. The capture/confirm proof harness and mock mode referenced here were removed in 0.3.34; commands cited (phase3_capture, phase3_confirm, phase3_confirm_all, capture_pad_bank, capture_buttons_plan) no longer exist.

Branch: opencode-phase3-review-20261217. Review only in this piece: no code changes, no commit.
Method: repo evidence only.
Status values (AGENTS lesson 30): PROVEN = hardware-proven prompt fact only; MODEL-ONLY = code
exists with applied:false/mock/model-only status; UNKNOWN = no repo evidence.

Prompt scope (G3_SONG, prompt line 72-73 and section 3): "Stock Song basics known. Implement
companion current/next/selected truth if route exists. HLD exit, beyond-16 steps, convert undo
are claimed; implement only if route proven, else fail-closed unknown. Flag deviation: direct
Song controller or forced HLD exit."

Note: prompt FACTS_0.3.32 contains no Song/HLD/beyond-16/convert hardware facts; those appear
only in CLAIMED (song_hld, beyond16, convert_undo). A claim is not proof (lesson 30).

## 1) Evidence table

| Item | Status | Repo evidence (file:line) | Notes |
|------|--------|---------------------------|-------|
| current | MODEL-ONLY | Companion highlights the row whose id equals state.transport.sequence, aria-current (companion/src/components/Phase3Panels.tsx:217,229,232); transport.sequence is model sequence_ (mod/src/state.cpp:322); sequence_ is written only by model commands and sidecar load (mod/src/state.cpp:922; mod/src/phase3.cpp:395,651-654,1690-1693); select_sequence sends stock MIDI Program Change, applied only if send succeeds, else "model only, not applied to unit" (mod/src/state.cpp:1401-1416, kMidiAppliedReason state.cpp:38-41); status item 3 "partial-route" (mod/src/phase3.cpp:820-824) | No unit-side ingestion route updates transport.sequence from the unit's real selection; harness lists "Screen wording for current/next/selected" as a manual prompt (tools/auto-confirm/harness.py:124-125). |
| next | UNKNOWN | No model field or code for a current/next song step during playback: SongStep has only id/sequence/repeats (mod/include/wingman/wingman.hpp:437-441); songPlaying_ is a bool (mod/include/wingman/wingman.hpp:595; mod/src/phase3.cpp:319,1712,1720); songToJsonUnlocked exposes steps/totalBars/playing only (mod/src/phase3.cpp:302-321). Claim exists in prompt CLAIMED; harness unknownClaim "Companion current/next/selected truth" (tools/auto-confirm/harness.py:118); unknownClaim[2] (mod/src/phase3.cpp:883) | No route exists to implement -> fail-closed unknown per prompt section 3c. |
| selected | MODEL-ONLY | Same mechanism as current: sequence-row selected class + aria-current derive from transport.sequence (companion/src/components/Phase3Panels.tsx:229,232); model selection via loadSequenceUnlocked (mod/src/phase3.cpp:383-403); sequence id 1-128 validation (mod/src/phase3.cpp:510; mod/src/state.cpp:1403); MCP get_sequences mock returns current (companion/mcp-server/index.mjs:311) | Selection is model-side only; no unit selection ingestion (see current). |
| HLD exit | UNKNOWN | Claim only: prompt CLAIMED song_hld; harness unknownClaim "Repeat/HLD exact exit and screen state, if Wingman claims it" (tools/auto-confirm/harness.py:119,124-125); confirm unknownCriteria "Beyond-16 mapping, hold exit, convert reachability, or bar evidence missing" (mod/src/phase3.cpp:863). HLD appears in repo only in these plan texts and docs/NEXT-BUILD.md:217 item 100 | No route code exists -> fail-closed unknown. |
| beyond-16 | UNKNOWN | Claim only: prompt CLAIMED beyond16; harness "Beyond-16 song step route and convert undo exposure, only if Wingman claims them" (tools/auto-confirm/harness.py:120); confirm failCriteria "Beyond-16 mapping ... missing" (mod/src/phase3.cpp:863). Model chain limits exist (max 256 steps mod/src/phase3.cpp:501,1770,1820-1822; repeats 1-64 phase3.cpp:515,1784,1813-1818) but these are model data, not a unit-side beyond-16 mapping route | Fail-closed unknown. |
| convert undo | UNKNOWN | No Song/sequence convert code in repo (remaining "convert" hits are unrelated Reboot-B2 poweroff conversion). Harness: "convert undo exposure, only if Wingman claims them" and "No insert/delete/convert is automated or retested" (tools/auto-confirm/harness.py:120,126-127); confirm automated evidence "project compare convert/undo", manual "convert undo offered" (mod/src/phase3.cpp:863) | Fail-closed unknown. |
| song chain edits | MODEL-ONLY | set_song_chain/add_song_step/remove_song_step/move_song_step/clear_song: reason kF17Reason "F17 model only: stock sequence/song dispatch hook unpinned, no hardware evidence yet; not applied to unit" (mod/src/phase3.cpp:35-37,1708); applied defaults false (mod/src/phase3.cpp:688); MCP mock returns mock:true applied:false (companion/mcp-server/index.mjs:661-696); clear_song needs confirm (mod/src/phase3.cpp:1710; index.mjs:172; test companion/mcp-server/test.mjs:183) | Stock Song list insert/remove/play order/start highlighted/export is documented stock, do not retest (mod/src/phase3.cpp:873; tools/auto-confirm/harness.py:115-117). |
| play_song partial route | MODEL-ONLY | Status item 3 "partial-route", appliedRoute true (mod/src/phase3.cpp:820-824); sends stock MIDI Program Change (firstSeq-1) + Start + clock for the first sequence only, applied=true only if Start send succeeds, reason "song start applied via stock MIDI Program Change + Start/clock for first sequence; later chain switching model-only, hardware verify pending" (mod/src/phase3.cpp:1722-1743); chainSwitching "model-only" (phase3.cpp:1748); MIDI unavailable -> kF17Reason + exact error (phase3.cpp:1740-1742); test env has no MIDI backend so test asserts applied false (tests/mod/test_main.cpp:997-1000); companion badge "Song playing (model)" (companion/src/components/Phase3Panels.tsx:294) | Transcribed status is "partial-route" (not the words model-only/partial); no prompt hardware fact for MIDI song start, so it is not PROVEN. Hardware verify pending on unit. |

Status counts: PROVEN 0, MODEL-ONLY 4, UNKNOWN 4 (8 table rows).

## 2) Deviation flags - direct Song controller, forced HLD exit

Prompt deviation_flag[direct_song_controller, forced_hld_exit]. Each deviation route is
default-off or fail-closed, labelled unproven, applied:false until hardware proof; Kramer
confirms the exact list before build/install (prompt DEVIATION; docs/NEXT-BUILD.md:217
item 100 "any future runtime loop/automation/transform/range/committed-page writes require
confirmation").

1. direct_song_controller - runtime direct write to the stock Song controller.
   Current state: NO such write exists. Fail-closed evidence: play_song uses stock MIDI
   Program Change + Start for the first sequence only and applied flips true only when the
   MIDI send succeeds (mod/src/phase3.cpp:1725-1743); later chain switching is explicitly
   model-only (phase3.cpp:1722-1724,1748); applied defaults false (phase3.cpp:688); MCP mock
   applied:false (companion/mcp-server/index.mjs:697-700); harness sends markers only
   (tools/auto-confirm/harness.py:122-123,128).
2. forced_hld_exit - forced HLD exit.
   Current state: no code implements any HLD exit; there is nothing to switch off. Any future
   route must be fail-closed unknown + capture plan (mod/src/phase3.cpp:863 unknownCriteria;
   tools/auto-confirm/harness.py:119,124-125).

No other Song deviation routes exist in this piece; no code changes were made.

## 3) Capture plan (G3)

Context (prompt CAPTURE): throwaway project, mod on stock, remove microSD boots stock easy.
Controls/screens below are only prompt-proven facts or repo capture-plan evidence
(mod/src/phase3.cpp:1124 item 3, companion/src/components/Phase3Panels.tsx:37,50,
tools/auto-confirm/harness.py:114-128). No invented buttons/knobs/screens; documented stock
Song basics are not retested (mod/src/phase3.cpp:873). No safeguards, restore gates or
do-not-press warnings (prompt rule 7).

1. Companion: Phase 3 status panel, "Capture 3" button (companion/src/components/
   Phase3Panels.tsx:37,50). Marker only; sends no control and guesses no identity
   (mod/src/phase3.cpp:1132-1133).
2. Make/open throwaway Seq 1 and Seq 2 with different pad pattern (mod/src/phase3.cpp:1124
   step 2). Sequence-mode field proven value 0x20ac (prompt FACTS_0.3.32 mode). Report the
   screen exactly.
3. Open stock Song as labelled, chain Seq1 x1 then Seq2 x1 (phase3.cpp:1124 step 3). Stock
   Song list insert/remove/play order are documented stock (phase3.cpp:873); report only
   what the stock screen shows.
4. PLAY from song start, report screen/sequence at each bar and when Seq2 starts
   (phase3.cpp:1124 step 4). Expected: chain switching must be observed, not assumed
   (phase3.cpp:1124 evidence); bar-switch timing measured from WAV (harness.py:123). No
   Wingman song audio is expected because no runtime song write exists (section 2).
5. During playback report the screen wording for current/next/selected (harness.py:124-125).
   HLD exit: manual report only if claimed, not automated (harness.py:119,126-127); report
   screen state at bar boundaries. Do not press unmeasured buttons - HLD identity is not in
   prompt FACTS_0.3.32 buttons_ch1.
6. Convert undo exposure: record only whether the stock Song screen offers convert/undo as
   labelled (harness.py:120,126); no insert/delete/convert is automated or retested.
7. STOP (phase3.cpp:1124 step 5).
8. Close/exit: press B1. Expected: returns to prior screen; popup field none 0x3080 if a
   popup was open (prompt FACTS_0.3.32 close=B1->none, none=0x3080).

Expected light/sound: LED TX mapping proven - LED CC equals pressed-button note, values 0 off,
1 idle, 2 active, 3 SHIFT-available, 6 SHIFT-active (prompt FACTS_0.3.32 led). Companion
"Song playing (model)" badge is model-side only (Phase3Panels.tsx:294).

## 4) Tests

Exist:
- tests/mod/test_main.cpp:973-1000: F17 default sequences + song with phase3Applied false
  (974-978); sequence switch recalls bars/mutes (979-988); create_sequence (989-992);
  add_song_step returns songStepId (993-996); play_song model-only, applied false, song
  playing (997-1000); phase3_status item 3 partial-route (1002-1007).
- companion/mcp-server/test.mjs:162-184: add_song_step (169-170), move_song_step reorder
  (171), play_song playing + metronome schedule (172-174), remove_song_step (175-176),
  clear_song confirm gate (183).
- tools/auto-confirm/harness.py:114-128: group-3 confirm plan; marker + evidence sources
  only, no automated insert/delete/convert (122-128).

Missing:
- set_song_chain: no behavioural test anywhere (tool list only,
  companion/mcp-server/test.mjs:12; mod tests never call it).
- Song chain sidecar round-trip: parse exists (mod/src/phase3.cpp:495-518) but the
  round-trip test never adds song steps (tests/mod/test_main.cpp:1249-1292 checks
  page/sequences/mutes/metronome/automation only).
- play_song applied=true path (MIDI send success): untestable without a MIDI backend; the
  test asserts applied false (tests/mod/test_main.cpp:997-1000).
- transport.sequence unit-truth ingestion: no route and no test (sequence_ written only by
  model commands/sidecar: mod/src/state.cpp:922; mod/src/phase3.cpp:395,651-654,1690-1693).
- "next" song step / playback position: no field (mod/include/wingman/wingman.hpp:437-441),
  no test.
- HLD exit, beyond-16 mapping, convert undo: no route code, no tests.
