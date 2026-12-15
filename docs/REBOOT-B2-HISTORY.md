# Reboot B2 history and hold record

Status date: 15 December 2026.

## Current decision

- Kramer said: “hold the fix, i want the reboot feature to move till after all phases complete. in the meantime, disable all reboot code so it doesn't affect any future testing.”
- Reboot B2 is therefore parked until after all WingmanQOL phases are complete.
- No Reboot B2 fix build is authorised by this record.
- Building is not installing. Any future resume needs Kramer's exact go-ahead for the exact version and scope, and installation needs its own go-ahead.
- The current card setting is `helper.reboot_b2=false`.
- Keep that setting false for normal testing.
- In the next authorised build, disable all Reboot B2 code paths so they cannot affect future testing. This record alone does not change code.
- “Disable all reboot code” means, at minimum:
  - no shutdown-prompt candidate detection;
  - no B2 reboot recording;
  - no reboot arming;
  - no final-command conversion;
  - no Reboot B2 surface parsing, tick work, transition logging, or card flushing;
  - no default-on behaviour from a missing setting.
- Preserve the measured evidence in this document for a later redesign.
- Do not restore `helper.reboot_b2=true` until the redesigned feature is separately approved and hardware-proven.

## Feature requirement

- Original request, 14 December 2026: when the power button is pressed while the MPC Sample is powered on, stock shows a shutdown prompt. Kramer wanted a Reboot choice on B2.
- The first recorded B1/B3 assumption was wrong.
- Hardware correction, 15 December 2026: B1 is No and B3 is Yes.
- Final intended prompt behaviour was:
  - B1: No, cancel shutdown;
  - B2: record a reboot request;
  - B3: Yes, confirm the stock shutdown sequence, with only the final power-off step changed to reboot.
- B2 alone must never reboot.
- B3 Yes alone must shut down normally.
- B1 No must clear any reboot request.
- Normal B2 Tune outside the shutdown prompt must remain untouched.
- Surface bytes must be observed only. They must not be altered, delayed, or swallowed.
- `autorun.sh` must never be renamed, hidden, or moved for this feature.

## Hardware facts captured

### Prompt behaviour

- The shutdown prompt appears on both the MPC screen and the companion Mirror.
- B1 No returns to the previous project screen.
- B3 Yes performs a normal shutdown.
- B2 during the prompt leaves the prompt on screen.
- Stock visibly ignores B2 in the prompt.
- The helper can see the physical B2 press and release during the prompt.
- B2 in the prompt produced no outgoing LED repaint burst in the capture.
- B1 after B2 produced the LED restore burst and returned to A01.
- The supervisor stayed quiet during the prompt capture.
- Mirror remained live and returned with the MPC screen.

### Surface identities

- Panel records are 32 bytes.
- MIDI bytes are at offset 16 in the record.
- B1 is channel 1 note 12.
- B2 is channel 1 note 13.
- B3 is channel 1 note 14.
- Button press velocity is 127.
- Button release velocity is 0.
- These identities were measured on Kramer's MPC Sample.

### LED traffic

- Real stock-to-panel LED traffic uses Control Change status `b0`.
- A controller value of 0 means LED off.
- A value above 0 means LED on.
- The shutdown prompt produced a burst of 18 distinct LED controllers turning off within about 3 milliseconds in the 0.3.18 failure log.
- The repeating heartbeat is transmit `b0 35`, about every 235 milliseconds.
- The heartbeat must be excluded from prompt-burst counting and after-B2 counting.
- Startup LED initialisation also produces large LED bursts.
- One recorded startup pattern was:
  - `candidate-open(off=14 on=1)`;
  - cleared by following receive activity;
  - `candidate-open(off=30 on=2)`;
  - cleared by the restore burst;
  - a near-miss with `off=30 on=19`.
- Plain meaning: the prompt signature is not specific enough during startup.

## Design used

- The helper inferred prompt presence from surface evidence because it cannot see the MPC screen or Mirror.
- First evidence was a burst of many distinct LED controllers turning off in a short window.
- Second evidence was B2 press and release while that candidate was open.
- A further check expected little or no LED repaint after B2, matching stock ignoring B2 in the prompt.
- Normal B2 Tune repaint was meant to clear the state.
- B1 No cleared the reboot request.
- A restore burst or other surface activity cleared the request.
- B3 Yes with a live B2 record armed a one-shot 60-second reboot window.
- Only a recognised final power-off call inside that window was meant to convert to reboot.
- Compound, quoted, or unrelated shell strings were never meant to rewrite.
- A failed converted call was meant to fall back to the original power-off call.
- Exact firmware fingerprinting gated the feature.
- `helper.reboot_b2=false` or an invalid value disabled it.
- A missing setting or `true` enabled it. That default-on rule is now considered unsafe for this feature.

## Version history

### Before 0.3.18

- Reboot B2 was logged but not built while a safe route was unproven.
- The prompt capture established B1 No, B2 ignored, and B3 Yes.
- Kramer then said: “add reboot to the next build”.
- Reboot B2 entered the 0.3.18 scope with ask-once and the pad bank indicator fix.

### 0.3.18

- Built and installed on 15 December 2026.
- Ask-once passed: Kramer reported “rebooted, and answered yes, no sceond prompt” [sic].
- Companion, Mirror, and pad bank indicator passed.
- Normal B2 Tune passed.
- Prompt B2 then B1 No cancel passed.
- Prompt B3 Yes alone shutdown passed.
- Boot after shutdown passed with no second prompt.
- Prompt B2 then B3 Yes failed. The unit shut down instead of rebooting.
- Log diagnosis proved the root cause of that failure:
  - ask-once and Reboot B2 mode were both on;
  - the prompt LED burst contained 18 distinct controllers turning off;
  - no candidate-open line followed;
  - B2 was logged as `b2-no-candidate`;
  - B3 was logged as `b3-no-candidate`;
  - no LED traffic arrived between B2 and B3;
  - the supervisor recorded a normal intentional shutdown with no relaunch.
- Cause: the transmit parser accepted note-style LED events but skipped real Control Change `b0` LED traffic.
- Host tests had passed because they used synthetic note-style LED events, not the measured bytes from Kramer's unit.
- Final power-off conversion remained untested because recording and arming were never reached.
- Kramer said “log for now”.

### 0.3.19

- Built and installed on 15 December 2026 as part of a combined build with true held SHIFT and synthetic surface pads.
- Reboot changes were:
  - accept Control Change `b0` LED events;
  - exclude heartbeat `b0 35`;
  - log candidate-open counts;
  - convert the recognised final `poweroff -w` form to plain `reboot`;
  - log the exact converted command;
  - add measured-byte host tests.
- Companion pads passed: sample played and the screen switched to the pad.
- True held SHIFT passed after a hard reload of the companion tab.
- SHIFT lock, hold, release, and disconnect watchdog passed.
- Reboot steps 1 to 5 passed:
  - normal B2 Tune;
  - prompt B2 then B1 No cancel;
  - prompt B3 Yes alone shutdown;
  - boot Yes with no second prompt;
  - the preceding regression checks in that test order.
- Step 6 failed: prompt B2 then B3 Yes shut down instead of rebooting.
- The surviving previous-boot log contained a false startup candidate, then heartbeat traffic, but no prompt candidate, B2 record, arm, or conversion.
- The prompt-window evidence was missing from the log tail.
- Two explanations remained possible:
  - prompt traffic never reached the tracked surface files;
  - the last log lines were lost at power-off before the exFAT card flushed them.
- The exact failed stage could not be proven from that log.

### 0.3.20

- Built and installed on 15 December 2026.
- Reboot changes were evidence-only:
  - force every Reboot B2 transition line to the card immediately;
  - let reboot lines bypass the capture-log size cap;
  - log B2 and B3 presses with candidate state;
  - log near-miss burst counts.
- Square Mirror pads passed.
- Companion header version passed.
- Companion pads passed.
- SHIFT lock and hold with confirmed status passed.
- Reboot steps 1 to 4 passed.
- Step 5 failed: prompt B2 then B3 Yes still shut down instead of rebooting.
- A new fault then appeared: Yes boots began shutting down by themselves from A01 after a short time.
- One Yes boot rebooted by itself back to the autorun Yes/No prompt.
- The unit was on USB power.
- The battery was full.
- Plain stock, answering No at the autorun prompt, stayed on A01 for two minutes.
- Yes boots shut down in about 42 to 54 seconds after stock launch.
- Supervisor logs proved an orderly system shutdown:
  - `supervisor received TERM/INT; shutdown requested, stock will not relaunch`;
  - stock exited cleanly with `rc=0`;
  - intentional shutdown exit;
  - no relaunch.
- Surface logs showed no B2 press, B3 press, B2 record, arm, or conversion for the self-shutdown boots.
- No scheduled shutdown was pending when checked.
- No shutdown jobs or targets were active at the capture moment.
- The shutdown requester was not named by the available logs.

## Isolation result

- Kramer approved one setting-isolation boot.
- The card was read through SD Card Access as drive D:.
- `settings.conf` had no `helper.reboot_b2` line.
- Because missing meant on, Reboot B2 had been enabled by default.
- Settings were backed up before the change.
- Only `helper.reboot_b2=false` and an isolation comment were appended.
- The change was verified as a two-line addition with all original bytes preserved.
- Kramer ejected the drive, exited SD Card Access, rebooted, and answered Yes.
- A01 stayed on for the full two-minute watch.
- Plain conclusion: the Reboot B2 enabled path is implicated in the self-shutdown and self-reboot fault.
- Keep `helper.reboot_b2=false` until a redesigned feature is approved and proven.

## Code diagnosis after isolation

- The Reboot B2 state machine does not itself initiate shutdown or reboot.
- It only observes surface traffic, records B2, arms after B3, and converts a later recognised final power-off call.
- With no B2 record, no arm, and no conversion line, the intended conversion path cannot explain the self-shutdown.
- Candidate expiry was 180 seconds.
- B2 record expiry was 60 seconds.
- Arm expiry was 60 seconds.
- None of those expiries sends a signal or executes a command.
- The 42 to 54 second shutdown timing does not match candidate expiry.
- Final-call hooks forwarded unchanged unless the arm was live.
- No arm means no conversion.
- The leading inferred cause is an indirect side effect of reboot observation being enabled.
- In 0.3.20, reboot transition lines were written and forced to the card from inside surface read, write, or poll hooks.
- Startup produced several such lines.
- The card flush ran while holding the capture-log mutex.
- Other surface logging threads had to wait for that mutex.
- Plain meaning: an exFAT flush can stall stock surface input/output threads.
- That breaks the helper rule that stock must never be blocked.
- With `helper.reboot_b2=false`, surface reboot parsing, tick work, transition logging, and those flushes are skipped, matching the stable boot.
- This remains an inferred cause, not a proven root cause, because flush duration and the shutdown requester were not recorded.
- A separate code defect was found: the power tick could run without the same mutex used by surface feeding and arm checks.
- That is a data race on candidate, near-miss, B2 record, arm, and expiry state.
- It does not directly explain an orderly system shutdown, but it must be fixed in any redesign.
- Startup LED initialisation must never open a shutdown-prompt candidate.
- Evidence logging must never block the surface path. Dropped evidence is acceptable; stalled stock is not.

## What is proven, inferred, and unknown

### Proven

- B1 is No, B2 is ignored by stock in the prompt, and B3 is Yes.
- The helper sees physical B2 during the prompt.
- Real LED traffic is Control Change `b0`.
- Heartbeat traffic is `b0 35` and must be excluded.
- 0.3.18 could not open the candidate because it skipped `b0` LED traffic.
- 0.3.19 and 0.3.20 still did not reboot on B2 then B3 Yes.
- Yes boots with Reboot B2 enabled later shut down or rebooted by themselves from A01.
- Those shutdowns were orderly, with clean stock exit.
- Plain stock stayed on A01.
- A Yes boot with `helper.reboot_b2=false` stayed on A01 for two minutes.
- The current safe setting is `helper.reboot_b2=false`.

### Inferred

- Prompt detection from LED burst plus B2 no-repaint is plausible, but not yet hardware-proven end to end.
- The 0.3.19 prompt evidence was probably lost or never captured.
- The self-shutdown was probably an indirect side effect of reboot observation, most likely card-flush or capture-mutex stall.
- The data race may have contributed, but that is not proven.

### Unknown

- Whether the candidate opened during the 0.3.19 and 0.3.20 prompt tests.
- Whether B2 was recorded in those tests.
- Whether B3 armed in those tests.
- Whether the final power-off call was seen in those tests.
- Whether converting that call to `reboot` actually reboots this unit.
- Who or what requested the orderly self-shutdown.
- Whether stock has a panel watchdog, heartbeat deadline, idle timer, or power-management deadline disturbed by the stall.
- Whether a supervisor or system shutdown-hook conversion layer would be safer than final-call conversion.

## Required state until after all phases

- Reboot B2 stays parked.
- Current card setting stays `helper.reboot_b2=false`.
- Future testing must not depend on Reboot B2.
- The next authorised build must disable all Reboot B2 code paths, not merely rely on the card setting.
- A missing `helper.reboot_b2` setting must not enable the feature.
- Normal shutdown prompt behaviour must remain stock: B1 No, B3 Yes shutdown, B2 no reboot function.
- Regression testing after the disable build should include:
  - Yes boot watched on A01 for at least five minutes;
  - normal B2 Tune;
  - prompt B2 then B1 No cancel;
  - prompt B3 Yes alone shutdown;
  - boot Yes with no second prompt;
  - companion pads, SHIFT, Mirror, and Browser output still working.
- Do not test B2 then B3 as a reboot feature while it is parked.

## Resume plan after all phases complete

Resume only when all WingmanQOL phases are complete and Kramer gives the exact go-ahead.

1. Re-read this document before designing anything.
2. Confirm the current firmware, card layout, settings, and surface identities again.
3. Treat the old implementation as evidence, not as a safe base to re-enable unchanged.
4. Make the feature explicit opt-in only. Missing setting means off.
5. Add a startup grace period so LED initialisation cannot open a candidate.
6. Require a fresh prompt burst after the grace period.
7. Remove all file writing and card flushing from surface read, write, and poll hooks.
8. Queue bounded evidence to a logger thread or memory-backed location. Never block stock for evidence.
9. Serialise every power-state access under one mutex, including tick and arm checks.
10. Keep several timestamped surface logs so one fault boot is not rotated away by later boots.
11. Add measured-byte tests for:
    - missing setting means off;
    - explicit true means on;
    - false means off;
    - startup burst during grace opens no candidate;
    - prompt burst after grace opens one candidate;
    - heartbeat never opens or clears a candidate;
    - B1 clears;
    - B3 alone stays shutdown;
    - concurrent tick and surface feeding is safe;
    - no card flush runs inside surface hooks.
12. Flag every deviation from the established boot and helper method in the build report, with standalone impact, before building or installing it.
13. Hardware proof order after an approved build and separate approved install:
    - explicit true setting;
    - Yes boot watched five minutes on A01;
    - normal B2 Tune;
    - prompt B2 then B1 No cancel;
    - prompt B3 Yes alone shutdown;
    - boot Yes with no second prompt;
    - prompt B2 then B3 Yes reboot last;
    - after reboot, confirm A01, companion, Mirror, and Browser output.
14. If the log then shows armed with no conversion, redesign conversion at the supervisor or system shutdown-hook layer with a one-shot reboot flag, keeping `autorun.sh` untouched.
15. If conversion is logged but the unit still powers off, prove what the reboot command does on the unit before trying another final command.

## Related records

- `docs/NEXT-BUILD.md` contains the running build and test log entries for 0.3.18, 0.3.19, 0.3.20, the self-shutdown, and the isolation result.
- This document is the consolidated Reboot B2 record to read first when the feature resumes.
