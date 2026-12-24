# NEXT BUILD DEEP ANALYSIS

- Recorded 25 Dec 2026.
- Neutral voice record for builders.
- Next-build item 23 removes SMB and AFP completely. Older SMB and AFP scope in this record is superseded and must not be built.
- Stock Save final route is SampQOL route, File page Save sidecar only. Older synthetic stock Save wording is superseded.
- No build starts from this record alone.

WingmanQOL next build deep analysis, items 1 to 21

Scope and source state
- Analysis only.
- No build, commit, push, package, install, reboot, merge, or device change was done.
- Installed build is 0.3.62 on the MPC Sample card.
- GitHub review branch is antigravity-20261218, head d9c93f3.
- GitHub main is c496592, unchanged and unmerged.
- Code inspected: VM working file
- Repo docs inspected: VM working file and DECISIONS-20261218.md.
- Memory inspected: ~/memory/topics/wingmanqol.md.
- Skill inspected: VM working file
- Approved UI screenshots are on the review branch under docs/ui-screenshots.
- The local 0.3.62 source tree does not contain docs/ui-screenshots, because the screenshots commit came after packaging.
- Builder base must include the screenshots commit, or the File, Pad Sample, and Song Arrange references can be lost.
- Repo NEXT-BUILD and DECISIONS files are stale for items logged after 0.3.61.
- Repo docs still carry superseded synthetic stock Save wording.
- Pending items 1 to 20 are not yet appended to repo next-build docs.
- Item 21 is already in repo DECISIONS and NEXT-BUILD files.
- No logged build item is dropped, deferred, phased, or labelled optional in this analysis.
- Scope, order, builder, version number, and exact go-ahead remain user decisions.

Executive grouping
- Group A, exact-part sound and device transport: items 1, 2, 3, 4, 5, 6.
- Group B, Companion truth and sidebar: items 7 and 14.
- Group C, Pad Sample data, layout, and Warp: items 8, 9, 10, 11, 12, 13.
- Group D, File page and project load/save meaning: items 15, 16, 17.
- Group E, hardware proof: items 18, 19, 20.
- Group F, device encoder and button behaviour: item 21.
- Highest risk is Group A, because current mute, solo, cell mute, playhead, and device double Stop state can look correct while sound is wrong.
- Second highest risk is item 16, because a Companion model bind can look like project load while the MPC Sample still plays the old project.
- Third highest risk is item 14, because Mirror can claim device Arrange while the device screen is still on a stock page.
- Fourth highest risk is Pad Sample data identity, because bank letter, waveform, name, Warp target, and Pitch target can all point at different pads.
- File redesign risk is mainly regression risk if the explorer is replaced instead of restyled.
- Sidecar hook risk is lower than first assumed, because much of the stock save/load hook already exists.
- Volume, Warp, and SMB/AFP risks are proof risks: file-level or host-level success does not prove hardware behaviour.

Risk ranking
1. Items 1 to 4 exact-part mute and solo sound.
2. Item 5 playhead exact start, because stock obedience to Song Position Pointer and Continue is unproven.
3. Item 16 real project load from double click.
4. Item 14 Mirror truth and helper overlay open acknowledgement.
5. Item 21 service-side undo and redo.
6. Items 8 to 13 exact 128-pad identity and Warp output behaviour.
7. Item 17 sidecar hook edge cases: rename-route save, non-load read-open, damaged sidecar, multiple close-writes.
8. Item 18 volume reload and gzip project rewrite.
9. Item 19 Warp render time, memory, playback glitching, and sound quality.
10. Item 20 SMB/AFP network reachability and real helper module closure.
11. Item 15 File redesign regression risk.
12. Items 6, 7, 11, and 13 are smaller, but each has a fake-done trap.

Shared root cause, items 1 to 4
- Companion rows use exact identity: project track, bank, pad.
- Example part key shape is trackIndex:bank:pad.
- Companion Mute sends set_part_mute.
- Companion Solo sends set_part_solo.
- Companion cell mute sends set_cell_part_mute.
- Service stores those exact part states in partMutes, partSolos, and step cellPartMutes.
- Service does not call a sound route for those exact part states.
- Existing sound route uses legacy wholeTrackMutes and legacy step cellMutes.
- Legacy lists store plain track or pad numbers, without bank and without exact part identity.
- Existing sound route ignores partMutes, partSolos, and cellPartMutes.
- Helper mute_tracks route synthesises stock mute-mode pad presses in the stock current bank.
- Helper route does not know overlay bank, Companion bank, project track, or exact part key.
- Toggle diffing is fragile: if stock mute state diverges from the service applied set, later toggles invert the wrong way.
- Service marks applied mutes when the trigger file write succeeds, not when the helper confirms execution.
- Helper can refuse a mute sequence, and no acknowledgement returns to the service.
- Mute sequence timing is slow: 160 millisecond steps, about 960 milliseconds for one pad, about 5.6 seconds for sixteen pads.
- Yellow pad flash is stock mute-mode lighting during the synthetic sequence.
- Unknown stock semantics: pad mute may be per-sequence recalled, or global to the program.
- Fix must re-apply exact-part desired silent set at Song step boundaries until stock semantics are proven.
- Recommended route to prove: bank-aware stock mute-mode sequence with bank switch, exact pad toggle, bank and selection restore.
- Rejected route: patching a mute field in the project file, because no live mute field is proven and reload would interrupt playback.
- Rejected route: filtering MIDI notes, because stock sequencer plays internally and WingmanQOL sends clock, Program Change, and transport only.
- Rejected route: internal stock mute call, because object, thread, arguments, and completion are unproven.

Item 1, Arrange Mute sound exact bank and pad
- Current route: Pages.tsx row Mute, store.ts setPartMute, phase3.cpp set_part_mute, model storage only.
- Row dims from partMutes, so screen can look muted while sound continues.
- Fix shape: one desired silent set engine in the service.
- Desired silent set comes from partMutes, partSolos, current step cellPartMutes, and legacy lists only during migration.
- Engine recomputes on mute change, solo change, cell change, Song step boundary, play start, seek, loop wrap, and stop handling.
- Engine emits exact bank and pad toggles through a bank-aware helper sequence.
- Engine groups toggles by bank to reduce bank switching.
- Applied set must be exact part keys, with honest failure reporting when the helper refuses.
- Decision needed: part mute silences Song playback only, or also live pad playing and standalone stock playback after Arrange exit.
- Decision needed: Song stop restores stock mutes, or leaves WingmanQOL mutes in stock.
- Decision needed: mute while stopped applies immediately with pad flash, or waits until Play.
- Decision needed: yellow mute-mode flash accepted, or helper suppresses and restores pad lighting.
- Decision needed: about one second mute latency accepted, or timing proof required to shorten steps.
- Hardware proof: mute B03 while stock bank is A; B03 silences, A03 does not.
- Hardware proof: unmute restores sound; mute survives step change and return; rapid mute, unmute, mute does not invert.
- Test gap: current host test proves sidecar persistence, not audible exact-pad silence.
- Fake trap: dimmed row plus saved sidecar must not be reported as mute works.

Item 2, Solo sound and Solo on clears Mute
- Current route: set_part_solo stores exact part only.
- Companion visuals dim non-solo rows, so screen looks correct while sound is unchanged.
- Device overlay renderer reads mute but ignores solo for row display.
- Decided precedence: solo wins over whole-row mute and cell mute, non-solo parts silent while any solo is on, multiple solos allowed.
- New rule: turning Solo on clears that row Mute state.
- Solo has no proven stock button route, so solo must be realised as muting every other exact part through item 1 engine.
- Solo scope is critical: used parts in the Song, current bank only, or all 128 parts.
- All 128 parts can mean tens of seconds of bank switching and pad flashing at current timing.
- Used parts in the whole Song is the audible-correct scope, including parts used only in later steps.
- Solo-clears-Mute must agree in service, Companion optimistic state, device overlay, Mirror batch, sidecar, and undo history.
- Decision needed: solo scope.
- Decision needed: turning Mute on while soloed is allowed, clears Solo, or is refused.
- Decision needed: turning Solo off leaves Mute cleared, confirming the plain reading of the new rule.
- Decision needed: cell mute still silences a soloed part in that step, or solo wins over cell mute as previously decided.
- Hardware proof: solo one part in a multi-bank Song; only that part sounds across step changes.
- Hardware proof: second solo adds that part; solo off restores all; solo on a muted row clears Mute everywhere and after reload.
- Test gap: no solo sound test, no solo-clears-mute test, no device solo display test.
- Fake trap: Companion undo currently does not restore partMutes or partSolos on the service, so undo can look correct briefly and then be overwritten by state sync.

Item 3, device SHIFT+MUTE exact part, dim, sound, pad lighting
- Current route: helper feedOverlayControl maps SHIFT+MUTE to mute_track.
- Service mute_track toggles legacy wholeTrackMutes by selected pad number, bank ignored.
- Device row dim reads exact partMutes, which mute_track never changes.
- Companion Mute state also reads partMutes, so Companion does not change either.
- Synthetic stock mute sequence toggles a pad in stock current bank, which may not be the overlay bank.
- Result matches the hardware report: sixteen pads flash yellow, row does not dim, track does not mute.
- Helper also sends synthetic SHIFT release while the physical SHIFT button may still be held, so stock SHIFT state can disagree with the button.
- Fix shape: device SHIFT+MUTE toggles exact selected project track, overlay bank, and selected pad through the same service function as Companion Mute.
- Row dim, Companion state, sidecar, and sound then share one state.
- Selected row label must show muted state; current selection colour can hide mute meaning.
- Pad lighting control needs helper transmit suppression or restore during the mute sequence, if flash is not accepted.
- Existing PAD BANK lighting restore is a precedent, but it covers pads 1 to 8 only and must not be broken.
- Decision needed: flash accepted or suppressed.
- Decision needed: SHIFT+MUTE on an empty row toggles state for later use, or does nothing.
- Decision needed: exact status-line wording, because repo docs and current code differ.
- Hardware proof: overlay bank different from stock bank; exact row dims on device and Companion; exact part silences; pad lighting returns; SHIFT release does not trigger stock unmute-all.
- Test gap: no bank-exact device mute test, no pad lighting restore test.

Item 4, device plain MUTE cell exact part
- Current route: plain MUTE sends mute_cell.
- Service toggles legacy step cellMutes by pad number, bank ignored.
- Sound route reads legacy cellMutes only for the currently playing step.
- Companion cell mute writes exact cellPartMutes, which the sound route ignores.
- Device and Companion cell mutes are therefore different states.
- Overlay dim checks both states, but exact part matching ignores project track in one path.
- Fix shape: plain MUTE toggles cellPartMutes for exact part key in the selected step.
- Item 1 engine applies the cell mute when that step plays and removes it at the next step boundary.
- Boundary handling must key on step instance, repeat, and loop wrap, not only step identity change.
- Legacy cell mutes are bank-ambiguous and must not be silently reinterpreted as bank A.
- Build report must state plainly if legacy cell mutes stop affecting sound and dimming after upgrade.
- Decision needed: plain MUTE while selected step is not playing stores state and applies when the step arrives.
- Decision needed: plain MUTE during playback of that step silences within mute-sequence latency, not instantly.
- Decision needed: cell mute shown by cell dim only, or row label too.
- Hardware proof: cell-mute B03 in step 2 only; step 1 sounds, step 2 silent, step 3 sounds; bank A same pad unaffected.
- Hardware proof: Companion cell menu and device plain MUTE toggle the same state; loop repeat stays muted every pass.
- Test gap: no cell mute boundary, repeat, loop, or bank-exact test.

Item 5, playhead exact start
- Current Companion play route resolves playhead bar to step and sequence, then sends Program Change and MIDI Start.
- Current device play route does the same.
- MIDI Start always starts the stock sequence at its beginning.
- Offset inside step, repeat, sequence, bar, and beat is never sent to the MPC Sample.
- Service bar resolver does not return offset inside the sequence.
- WingmanQOL clock starts at the playhead bar, while stock sound starts at the step beginning, so position and sound disagree.
- Companion seek keeps beat fraction, but play route floors to integer start bar.
- Device encoder selection sets playhead to selected step start bar.
- Seek while playing changes WingmanQOL clock position and may send Program Change, but stock keeps playing from its old position.
- Loop brace wrap sends Program Change only, so a brace starting mid-sequence cannot be honoured by stock.
- Fix option to prove: Program Change, Song Position Pointer, Continue, then clock with matching pulse offset.
- Song Position Pointer value is in sixteenth notes and needs bar-in-sequence, beat, and sixteenth offset.
- Unproven: stock honours Song Position Pointer and Continue under MIDI Clock sync.
- Unproven: pointer is interpreted inside current sequence, not as stock song position.
- Unproven: notes exactly on the offset tick sound.
- Rejected option: fast pre-roll with clock withholding, because skipped bars would sound unless every part is muted first.
- Rejected option: temporary sequence copy, because no proven stock sequence writing route exists.
- Rejected option: internal stock position call, because object and thread route are unproven.
- Decision needed: exact means bar, beat, or sixteenth.
- Decision needed: seek while playing jumps immediately or at next bar.
- Decision needed: long sample started before the offset does not sound from the middle; accept or require another route.
- Decision needed: playhead inside or outside loop brace behaviour.
- Hardware proof: four-bar sequence with distinct sound per bar; playhead at bar 3 starts with bar 3 sound.
- Hardware proof: beat offset, second repeat offset, loop brace mid-sequence, seek while playing.
- Test gap: MIDI backend tests can prove bytes sent, not stock obedience.
- Fake trap: Song Position Pointer sent must not be reported as exact start proven until hardware sound proves it.

Item 6, device double Stop immediate
- Current route: overlay swallows physical STOP and emits transport_stop per press.
- Service transport_stop stops WingmanQOL clock and sends MIDI Stop only.
- No double-press timing exists in the overlay path.
- Long samples keep ringing because MIDI Stop and all-notes-off do not silence them.
- Synthetic double STOP surface sequence is the proven stop-all route.
- Companion double-click Stop already reaches stop_all and helper double_stop.
- Device double Stop never reaches stop_all.
- Recommended fix: helper timestamps STOP presses, first press stops transport immediately, second press inside the window emits stop-all.
- Service shares existing stop_all logic: MIDI Stop, controller all-sound-off, note-offs, helper double_stop, autosave flush.
- Service-side timing is weaker because overlay command file polling latency is unmeasured.
- Passing STOP through to stock splits transport ownership and can desync WingmanQOL clock.
- Timing honesty: silence happens at the second synthetic STOP press, about 230 milliseconds after the trigger reaches the helper, plus trigger latency.
- Helper refusal cases must be reported plainly, not silently believed.
- Decision needed: double-press window length and feel.
- Decision needed: double Stop while already stopped but sample ringing still stops all sound.
- Decision needed: triple press behaviour.
- Decision needed: device double Stop also stops Companion browser cell preview, or preview stays separate.
- Hardware proof: long sample ringing in Arrange, double STOP silences it; single STOP stops transport and sample rings; slow presses do not stop all.
- Test gap: no timed physical double-STOP overlay test.

Item 7, hide Tracks from Companion sidebar
- Current route: types.ts PAGES includes Tracks, App.tsx Sidebar renders every page, PageBody still renders Tracks components.
- Root cause: sidebar list and page registry are the same list, with no hidden-page concept.
- Fix option hide only: filter Tracks in Sidebar or add hiddenFromSidebar, keep page identity and components for fallback compatibility.
- Fix option remove fully: larger change across Companion, service page lists, defaults, and orphaned panels; not what hide means.
- Risk: service and Companion defaults still fall back to tracks in several places.
- Risk: Song overlay exit can fall back to tracks.
- Risk: hiding the button while fallback still opens Tracks leaves the user on a page with no active sidebar item.
- Decision needed: fallback page when current page is Tracks: Song Arrange, Pad Sample, or another named page.
- Browser proof: sidebar has no Tracks; fresh load, Follow-unit change, overlay exit, and stale service state never land on hidden Tracks.
- Test gap: no Companion component tests.
- Fake trap: screenshot with no Tracks button does not prove Tracks cannot open by fallback.
- Token estimate: 2,000 to 4,000 including redirect and browser check.

Shared root cause, items 8 to 13
- Pad Sample reads legacy sixteen-pad model state.pads.
- Real parsed project samples live in musicalTracks sampleNameForNote, sampleFileForNote, noteForPad, and volumeForPad.
- Project parser reads instruments 0 to 127 and layer sample files.
- Parser does not fill legacy pads sample name and path.
- Project bind clears musical tracks and reparses, but does not rebuild legacy pads from the project.
- Pad Sample can therefore show empty name, empty waveform, empty tiles, and wrong Warp or Pitch target while Song Arrange rows are correct.
- Exact identity already used by Song Arrange: padIdx equals bank index times sixteen plus pad minus one; midi note from noteForPad or fallback 36 plus padIdx.
- Fix option A: Companion derives 128 exact bank and pad samples from musicalTracks.
- Fix option B: service fills legacy sixteen pads for current bank; risky because legacy pads are editable and device bank may be unknown.
- Fix option C: explicit 128-pad sample state from service, or one typed Companion derivation used by every Pad Sample action.
- Cleanest truth model is exact bank and pad identity everywhere Pad Sample acts.
- Decision needed: selected musical track only, or all musical tracks.
- Decision needed: sample name means file stem, or another stock instrument name.
- Decision needed: first active layer only, or layered pad display rule.
- Decision needed: sample path root handling for card, internal, absolute, and ProjectData relative paths.
- Current probe root is hardcoded to card, so internal project samples can fail silently.

Item 8, Pad Sample main waveform and selected sample name
- Current route: SamplePanel title shows bank and pad, plus sample name only if legacy pad name exists.
- Main waveform probes only legacy selected pad path through sample-info.
- Sample-info returns 64 peaks for WAV only; FLAC and MP3 return preview-only detail and no peaks.
- Errors are swallowed, so empty peaks draw nothing and no failure state appears.
- Trim shade always renders; with no waveform it becomes the dark-red empty box reported.
- Canvas backing size is fixed while CSS stretches; resize redraw is not handled.
- Ruler numbers 1 to 8 are decorative, not proven sample bars or time.
- Fix shape: derive selected exact bank and pad sample, probe real path with correct root, surface plain failure state.
- Peak route option: existing arrange peaks cache with pending polling and byte-to-float conversion.
- Peak route option: keep sample-info, but surface decode status and error, support internal root, accept 64-bin WAV only.
- Hide trim shade and playhead when no sample or no peaks; red shade must not look like waveform.
- Decision needed: waveform resolution, empty or missing wording, ruler keep, remove, or make real.
- Browser proof: real project name and waveform match sample; empty pad honest; internal project loads; missing file shows no fake waveform.
- Hardware proof: Companion selected pad and bank match device before claiming sync.
- Test gap: no test that parsed project instruments populate Pad Sample.
- Token estimate: 6,000 to 10,000 if shared exact-pad derivation is paid here.

Item 9, pad waveforms and pad sample names
- Current tile label renders pad number and legacy sample name inside the pad.
- Tile canvas reads peaksByPath for tile sample path.
- Peaks are populated only for selected sample path, so unselected filled pads cannot show waveforms.
- Label position conflicts with approved skill: pad number and sample name label under pad.
- Canvas drawing during render can miss later peak arrival unless redraw is explicit.
- Fix shape: fetch peaks for all sixteen pads in current bank, cache by path, ignore stale bank responses.
- Prefer arrange peaks cache over sixteen sample-info decodes on every bank change.
- Restructure tile as pad button plus label under it, with click target decided plainly.
- Empty pads show no waveform and no fake name.
- Filled pads show waveform and truncated name, with full name in title and accessibility label.
- Risk: sixteen simultaneous probes can load service and CPU; concurrency limit must not be silent.
- Risk: same sample on multiple pads should share cache.
- Risk: long names must not push grid height.
- Browser proof: mixed filled and empty pads, long names, reused sample, bank switch while peaks pending.
- Hardware proof: names and waveforms match device pads for that bank.
- Test gap: no tile peaks or label placement render test.
- Token estimate: 5,000 to 9,000 shared with item 8 peak route.

Item 10, Pad Bank buttons load bank pad data
- Current route: SamplePanel local padBank state initialised once from device bank letter or A.
- Bank buttons only change local letter.
- Ordered pads always come from same sixteen legacy pads.
- Title and accessibility labels change bank letter, but sample data does not.
- Pad click sends pad number only, without bank identity.
- Root cause: bank is cosmetic local UI state, not part of pad identity.
- Fix option browse only: bank buttons change which exact sixteen of 128 samples display; device bank unchanged.
- Fix option device bank change: bank buttons send real PAD BANK route and wait for device bank confirmation.
- Device bank route is hold PAD BANK plus pad choice, not a simple set-bank command.
- Local bank must not fight user browsing when device bank changes.
- Unknown device bank must not silently become bank A.
- Decision needed: Pad Bank buttons browse Companion only, or change MPC Sample bank too.
- Decision needed: clicking pad in another bank selects only, triggers browser audition, triggers device pad, or changes device bank then triggers.
- Decision needed: first shown bank when device bank is unknown.
- Dependencies: items 8, 9, 11, 12, and 13 need exact bank and pad identity.
- Browser proof: banks A, B, and H show different real names and waveforms; title matches tile.
- Hardware proof: browse-only leaves device unchanged; device-change route matches bank light, screen, and sound.
- Fake trap: changing letter, colour, or accessibility label without data change is the current bug.
- Token estimate: 6,000 to 12,000 browse only; 15,000 to 30,000 with device bank switching and confirmation.

Item 11, pad grid fit, label position, selected glow
- Current panel grid has fixed gaps and no viewport-height fit.
- Waveform box is fixed height, bank strip is fixed height, pad tile height grows with panel width.
- No minimum-height-zero row sizing ties pads to browser height.
- Selected glow CSS exists; it was not visible because bottom row sat below the browser viewport.
- Label inside tile conflicts with approved label-under-pad design.
- Fix shape: viewport-fit grid with header, waveform, controls, bank strip, and pads taking remaining height.
- Keep four by four pads and MPC order 13 to 16, 9 to 12, 5 to 8, 1 to 4.
- Include label row in height sizing so labels do not push bottom row out.
- Preserve selected glow inside visible area with Inspector open and closed.
- Decision needed: minimum browser height and width for no page scroll.
- Decision needed: short screen shrink order: waveform, controls, or pads first.
- Decision needed: label under pad clickable or not.
- Browser proof: desktop, short laptop height, narrow width, Inspector open and closed; bottom row and glow visible; no overlap.
- Test gap: no visual layout regression test.
- Token estimate: 4,000 to 8,000.

Item 12, Warp BPM and Warp button real helper
- Current Companion runWarp sends start_sample_job with engine, pad, timeFactor, and tune semitones.
- BPM knob changes local state only until Warp button.
- Time factor equals transport BPM divided by Warp BPM, clamped 0.25 to 4.0.
- Service wingman0336 intercepts start_sample_job and rejects Rubber Band R3 and Signalsmith as library not bundled.
- Real helper route exists in media_ops processWavFile and spawns warp-rubberband or warp-signalsmith.
- Only caller is file process-wav endpoint requiring confirm, source, and destination.
- Companion Warp never calls that endpoint.
- Helpers exist in mod/bin with licences and source notes; hardware run is not proven.
- Selected pad sample path may be empty from shared Pad Sample data root cause.
- No output path, preview, replace, assign, progress, cancel, or result display exists in Pad Sample.
- Engine default mismatch: service model can default to rubberband-r2, Companion displays rubberband-r3, Settings offers R3, Signalsmith, and Wingman DSP.
- Skill decision is both Rubber Band R3 and Signalsmith Stretch, choice in Settings.
- Keeping Wingman DSP as third engine needs explicit decision.
- Semitone trap: Warp passes Pitch knob tune semitones, while Warp time-stretch should not change pitch unless user decides combined behaviour.
- Double-apply trap: baking tune into file while stock pad tune remains set can shift pitch twice.
- BPM trap: formula assumes transport BPM is sample original BPM; that is not proven.
- Trim trap: helper processes whole file and ignores trim start and end.
- Blocking trap: helper wait is synchronous and can stall service request handling on long samples.
- Memory trap: helpers load whole sample and whole output in RAM; long stereo sample at high time factor can pressure memory.
- Format trap: helpers read 16-bit PCM or 32-bit float WAV only; FLAC, MP3, and 24-bit need decoded working file or plain refusal.
- Fix option: wire start_sample_job to exact sample path, output path, engine, time factor, semitones, and plain result.
- Fix option: Companion calls process-wav endpoint directly, with assignment still handled by service model.
- Async job is cleaner for long files, but helper has no progress protocol; progress must not be modelled as real.
- Decision needed: output preview only, new file, replace with confirm, assign to same pad, assign to empty pad, or download.
- Decision needed: destructive replace confirmation wording, backup, and naming.
- Decision needed: original BPM source: transport, detected, user-entered, or metadata.
- Decision needed: Warp semitones fixed at zero, or Pitch knob combined intentionally.
- Decision needed: whole file or trimmed region.
- Decision needed: keep or remove Wingman DSP engine.
- Host proof: output duration and pitch check for both engines.
- Browser proof: running, success, and failure states; waveform and name refresh after assign or replace.
- Hardware proof: helper runs on MPC Sample, render time acceptable, output plays on correct pad, ear test quality.
- Packaging proof: helper binaries, licences, pins, and executable permission included.
- Test gap: no start_sample_job to helper test, no output assignment test, no destructive replace test.
- Token estimate: 12,000 to 20,000 non-destructive route; 20,000 to 35,000 with replace, assign, async job, trim, and hardware proof handling.

Item 13, BPM and Semitone knob enabled look
- Current knobs render without disabled state.
- Knob component dims only when disabled is true.
- Label and value colours are weak on beige Pad Sample panel.
- Panel-tone arc track is close to group background.
- Empty and non-empty sample state is not passed to knobs.
- Fix shape: disabled state from exact bank and pad sample presence.
- Add scoped Pad Sample knob label and value contrast when enabled.
- Darken panel arc track or scope knob styling without changing every Companion knob silently.
- Decision needed: empty sample truly disables turning, recommended, or only looks disabled.
- Decision needed: Warp button also disables when sample empty.
- Browser proof: filled pad knobs readable and turn; empty pad knobs dim and cannot turn by drag, wheel, or keyboard.
- Fake trap: brightening CSS while empty knobs still turn fails the clarification.
- Token estimate: 2,000 to 4,000 after exact sample identity exists.

Item 14, Companion Song Arrange opens device Arrange and Mirror truth
- Current Companion setPage sends set_companion_page with followUnit.
- Service sets Song overlay view to Arrange, enters overlay model, writes overlay state, writes helper trigger overlay_open follow.
- Helper trigger handler handles overlay_exit but has no overlay_open branch.
- Trigger is consumed and ignored.
- Helper overlay open state stays false, display suppression and blit never start, device stays on stock page.
- Service model already claims overlay open before helper confirmation.
- Mirror frame route branches on service overlay open and returns synthetic Arrange batch claiming live and not stale.
- Inspector Mirror therefore shows Arrange while MPC Sample screen does not.
- This breaks the rule that Mirror shows the actual MPC Sample screen.
- Normal device open path increments overlay session, starts watcher, refreshes display, restores stock display on failure, and sends overlay_error.
- Fix shape: helper overlay_open branch mirrors just-opened path and reports success or failure.
- Service must not claim device Arrange until helper confirms.
- Pending state must keep Mirror on stock screen until acknowledgement.
- Timeout and failure must be plain and must not leave model falsely open.
- Exit path needs the same truth check before Mirror switches back to stock.
- Decision needed: Follow unit off still opens device Arrange, or only Follow unit on.
- Decision needed: pending Mirror shows stock only, or stock plus plain opening or error text with exact wording.
- Decision needed: popup or menu state on device blocks overlay open or opens anyway.
- Dependencies: overlay state file must contain Arrange view and current bank rows before blit.
- Dependencies: helper bank letter must match device bank; stock restore page must stay correct.
- Hardware proof required: Companion click changes device screen to Arrange, Mirror matches device, controls work, exit restores prior stock page.
- Failure proof: helper or display unavailable leaves Mirror on stock and shows plain failure.
- Test gap: no Companion overlay_open trigger test, no Mirror stock-until-ack test.
- Token estimate: 10,000 to 18,000 including pending, acknowledgement, error state, and hardware-test preparation.

Item 15, File page redesign approved mockup
- Approved design: beige hardware panel, Mirror button style, blue gradient buttons, orange active highlight, green active, black or dark buttons, uppercase labels.
- Back, Forward, and Up use left, right, and up arrows.
- Inspector sits at right side, not below File page.
- Uploads, Trash, Snapshots, and Mirror sit inside side Inspector.
- Internal, SD, and Servers tabs are red; selected tab has orange highlight.
- Current File page uses Chonky2 dark explorer with Card, Internal, SMB, and AFP tabs.
- Chonky draws breadcrumbs, navigation, search, sort, list or grid, context menu, and drag-drop.
- Preview aside sits inside File page.
- Inspector is right side in wide shell and stacks below in narrow shell.
- Uploads, Trash, and Snapshots already bridge into Inspector; Mirror already sits in Inspector.
- Current CSS scopes Chonky to dark colours; beige, red, and orange File theme is not built.
- Fix option restyle Chonky: keep search, sort, drag-drop, context menu, Modified column, and network read-only behaviour.
- Restyle risk: Chonky injected stylesheet and internal classes can fight overrides; arrow replacement may not be exposed cleanly.
- Fix option replace explorer: full mockup control, but search, sort, selection, keyboard, context menu, drag-drop, move, copy, and network behaviour must be rebuilt.
- Replace risk is much larger than restyle risk.
- Decision needed: SD means current Card; Servers combines SMB and AFP, or tabs stay Card, Internal, SMB, AFP with mockup colours only.
- Decision needed: combined Servers protocol choice inside the tab.
- Decision needed: preview aside stays in File page, moves to Inspector, or is removed.
- Decision needed: narrow screen Inspector stacking width.
- Decision needed: Save Project label and behaviour under sidecar-only decision; redesign must not silently change scope.
- Decision needed: upload dropzone, server form, dialogs, and Inspect Kit result restyle only or layout change too.
- Dependencies: item 16 double-click project load likely lands in File explorer action handler.
- Dependencies: SMB and AFP read-only, saved password on card, autorun and system visibility rules must not regress.
- Browser proof: screenshots against mockup, tabs, selected orange, arrows, Inspector right, Uploads, Trash, Snapshots, Mirror visible.
- Functional proof: Back, Forward, Up, breadcrumbs, upload overwrite dialog, trash and restore, SMB and AFP read-only.
- Test gap: no FileExplorer render or visual tests.
- Fake trap: beige outer panel with dark explorer chrome inside does not match mockup.
- Token estimate: 10,000 to 18,000 restyle; 35,000 to 60,000 replace explorer.

Item 16, double-click project file load warning
- Ambiguity: logged wording says Pad Sample double click project file, but Pad Sample has no file list.
- Likely surface is File page or Sample Select file list; builder must not guess.
- Current File double click navigates folders and only selects files.
- Project file extension is treated as kit-like for Inspect Kit, but no Load Project action or dialog exists.
- Approved warning: loading project replaces current project and unsaved changes will be lost.
- Approved buttons: Load Project and Cancel.
- Critical trap: existing load_project command binds Companion and service model only.
- Existing load_project parses project file, loads sidecar or empty Song, and remembers project.
- Existing load_project does not load project into stock MPC Sample memory.
- Wiring double click to load_project and calling it loaded would make Companion and device disagree.
- Option A: warning plus model bind only, honestly labelled; does not meet load as project on device.
- Option B: synthetic stock Project menu Load route; needs highlight verification, folder navigation, file selection, prompts, and completion proof.
- Synthetic Load has the same flimsiness concern raised for synthetic Save.
- Option C: internal stock load call; object lifetime, thread, arguments, and completion unproven.
- Option D: user loads through stock Project menu and WingmanQOL hooks read-open for sidecar; double click itself does not load device project.
- Decision needed: exact surface.
- Decision needed: real device load required, or model bind with honest wording.
- Decision needed: card and internal only, or network project file too.
- Network project load would need copy-to-card first or plain refusal, because network tabs are read-only.
- Decision needed: ProjectData folder, uppercase extension, missing ProjectData, corrupt project error behaviour.
- Decision needed: Enter key and context-menu Load Project included, or double click only.
- Dependencies: item 15 File redesign, items 8 to 10 pad data refresh, item 14 Mirror truth.
- Browser proof: warning shows, Cancel changes nothing, Load Project shows plain success or failure.
- Hardware proof: device project name, pads, sequences, Song Arrange, Mirror, and sound match loaded project.
- Failure proof: corrupt, missing, or network project does not half-bind Companion to a project the device did not load.
- Test gap: host tests cover model bind and sidecar load, not stock device load or File double click.
- Token estimate: 4,000 to 7,000 warning plus model bind only; 30,000 to 60,000 or more for real stock load route proof.

Item 17, File Save sidecar only and hook stock save and load
- Decision: follow SampQOL route.
- File page Save is sidecar only.
- Stock project file is saved by the user through stock Project menu flow.
- WingmanQOL hooks stock project save and load so sidecar saves and loads with stock project.
- No synthetic menu route, no internal save call, no probe.
- Current File button sends save_project but label still says Save Project (stock + sidecar).
- That label is wrong under the sidecar-only decision.
- Seq Record button sends save_project with projectName and triggerStockSave true.
- Service ignores projectName and stops stock save honestly with highlight-unverified.
- No synthetic SHIFT+PAD16, encoder, or B3 sequence is sent in 0.3.62.
- Diagnostics already record loaded path, writable state, read-only demo, sidecar path, sidecar success, stock triggered false, completion signal, helper close-write, dirty state, and save failure.
- Main finding: stock save and load hook is already substantially built.
- Helper accepts project paths with project extensions and excludes decoy, temp projects, and sidecar files.
- Helper classifies read-open and write-open from open flags or fopen mode.
- Helper emits close-write or close-read for tracked file descriptors.
- Helper appends project events to an append-only event file.
- Service polls project events, deduplicates sequence numbers, binds load on read-open, and binds save on close-write.
- Binding save on close-write is correct because stock has finished writing before sidecar flush.
- Load bind flushes old Song under old binding, clears state, parses project, keeps initial stock Song fallback, loads sidecar or initial steps or empty, and remembers project.
- Load never adopts previous unsaved Song.
- Save bind handles save-as, first-save adoption, fingerprint probe, forced dirty flush, unsaved marker removal after success, and remembered project update.
- Sidecar writes beside project file, or to unsaved-song file when no project is bound.
- Read-only demo sidecar write fails plainly instead of writing to an invented fallback folder.
- Gap: wrong File label and wrong promise.
- Gap: dead triggerStockSave path still shipped and could tempt a future builder to finish the rejected synthetic route.
- Gap: save_project with arbitrary path can bind sidecar beside a non-existent project and rebind remembered project.
- Companion sidecar Save should flush bound project or unsaved song only; explicit path needs existence verification or refusal.
- Gap: helper does not hook rename.
- If stock save writes temporary file and renames over project file, close-write may name the temporary path and final project event may never arrive.
- Hardware proof must establish direct write versus temp-plus-rename route on firmware 1.4.0.8.
- Gap: any read-open binds load, including preview, inspect, copy, or menu browsing reads that are not user load.
- Non-load read could switch bound project and sidecar under the user.
- Gap: multiple close-writes can rebind and reflush sidecar repeatedly and can race a half-saved project.
- Close-write coalescing behaviour must be plain, not a silent guard.
- Gap: stock save currently clears damaged-sidecar protection and can overwrite damaged sidecar without a WingmanQOL edit.
- Decision needed: stock save overwriting damaged sidecar approved, or damaged sidecar stays untouched until WingmanQOL edit.
- Gap: read-only demo Companion sidecar Save fails plainly; fallback sidecar location decision remains paused and must not be invented.
- Gap: fingerprint probe failure after stock save can make next load report mismatch and disable undo history.
- Gap: append-only event file has no rotation and sequence restart can cause skipped or replayed events.
- Gap: poll latency means immediate power-off after device save can miss sidecar flush; exposure window needs measurement.
- Decision needed: exact File button label and exact sidecar-only result wording.
- Decision needed: Seq Record Save Project button and project-name input stay, move, or are removed.
- Decision needed: triggerStockSave code removed entirely, or kept as permanent honest false diagnostics.
- Decision needed: Companion message after device stock save, with exact wording, or Settings Log only, or nothing.
- Hardware proof: throwaway writable project, Companion Song edit, device stock save, helper events name final project path, sidecar updates after close-write.
- Hardware proof: save-as new name, first save unsaved project, load different project, load same project after save, browse Load list without loading, read-only demo save-as.
- Hardware proof: immediate power-off after device save, or measured exposure window reported plainly.
- Test gaps: rename-route save, non-load read-open, multiple close-writes, damaged sidecar across stock save, arbitrary-path save, save-to-load fingerprint round trip, File label truth.
- Token estimate: 25,000 to 45,000 code; 15,000 to 30,000 hardware proof; add 20,000 to 35,000 if rename hook is needed.

Item 18, volume write and reload proof
- Read route is real: parser reads instruments padIdx mixable.volume into volumeForPad for musical drum tracks.
- Companion knob uses volumeForPad; missing volume disables knob honestly.
- Write route patches project file on disk through set_part_volume.
- Patcher replaces only the numeric volume token by byte span and does not reserialise the whole project JSON.
- Gzip project files are decompressed, patched, and recompressed.
- Backup file is created beside project only if it does not already exist.
- Temporary file is renamed over the project file.
- Result says applied true, reloaded false, with warning that reload interrupts playback and discards unsaved stock edits.
- Companion optimistic update shows new volume even if service patch fails, until next state refresh.
- Central gap: file write is proven at file level, unit reload is not.
- Stock holds old volume in memory until project reload, so knob change can be inaudible.
- Saving stock before reload overwrites patched project file with old in-memory volume and silently loses the change.
- Applied true overclaims because file is applied and unit is not.
- No reload route exists in the command.
- Reload cannot be silent because it interrupts playback and discards unsaved stock edits.
- Backup trap: backup is created once and never refreshed, so later patches have stale backup.
- Extra backup and temporary files beside projects need File page listing, trash, rename, and copy behaviour decided.
- Gzip rewrite risk: stock must still load recompressed project file; hardware proof is missing.
- Plain JSON host test does not prove gzip path.
- Power-loss risk: gzip path needs shared power-loss-safe write routine or plain stated difference.
- No verify-after-write re-reads the patched file and confirms volume and parse health.
- Identity trap: explicit trackIndex and padIdx fields can override partKey and patch a different pad.
- Non-drum tracks show disabled volume knobs; build report must state that plainly.
- Volume law: fader minimum, middle, maximum mapped to mixable.volume 0.0, about 0.535, and 1.0 in throwaway proof.
- Knob percent is percent of mixable.volume, not perceived loudness and not device fader position.
- Same pad volume changes live pad play and every sequence using that pad; UI hint wording needs user decision.
- Decision needed: manual reload only, confirm-then-reload, or file-only knob labelled as effective after reload.
- Decision needed: backup refresh policy and backup file visibility.
- Decision needed: exact warning wording for unsaved stock edits and playback interruption.
- Fix shape: honest applied state separating file patched from unit reloaded.
- Fix shape: Companion failure rollback or plain failure display.
- Fix shape: verify after write by re-reading and parsing patched project.
- Fix shape: partKey and explicit identity fields must agree.
- Hardware proof: throwaway pad at 0 percent silent after reload, 100 percent full after reload, about 50 percent compared with device fader middle.
- Hardware proof: patch then stock save without reload confirms expected overwrite loss and exact order of operations.
- Hardware proof: gzip project reloads cleanly with sequences and samples intact.
- Hardware proof: bank B to H pad changes correct pad and leaves bank A unchanged.
- Hardware proof: read-only demo and unsaved project refuse plainly with no fake knob movement.
- Test gaps: gzip patch, reload, verify-after-write, identity mismatch, backup staleness, Companion failure rollback.
- Token estimate: 12,000 to 25,000 proof and honest labelling; 35,000 to 60,000 with reload flow and hardening.

Item 19, Warp CPU, latency, and quality ear test
- Ear test cannot be meaningful until item 12 Warp route works through the product.
- Current Warp button is rejected before helper execution.
- Real helpers exist and are packaged, but Companion route does not reach them.
- Rubber Band helper uses offline finer engine, standard window, crisp transients, compound detector, laminar phase, single thread, smoothing off, formant-shifted pitch, high pitch consistency, channels apart.
- Signalsmith helper uses presetDefault and transpose semitones with exact whole-file render.
- Settings engine choice exists, but default inconsistency remains.
- Latency means offline render wall-clock time and playback glitching during render, not audio-path latency.
- Report render seconds per minute of audio separately from playback, Mirror, and encoder behaviour during render.
- Single-thread Rubber Band protects playback but slows job; threading trade-off needs measurement and user decision.
- Whole-file memory load risks pressure on long stereo samples, especially at high time factor.
- No progress or cancel exists in the blocking helper route.
- Quality traps: drum transient smear, melodic loop artefacts, vocal formant change, stereo image change, clipping, silence padding, loop point damage.
- Objective checks: output duration equals input duration times time factor, peak before and after, no clipping, no start or end silence padding, stereo preserved, loop still loops.
- Ear material should include drum loop, melodic loop, and tonal or vocal sample if chosen.
- Ratios should include small tempo change, half and double time, pitch-only plus and minus two semitones, and plus and minus twelve semitones if pitch bake is decided.
- Licence reporting: Rubber Band GPL, Signalsmith MIT, notices in mod/bin licences.
- Complex Pro quality is a target only and must not be claimed before ear test.
- Decision needed: acceptable render time and whether playback must stay glitch-free during Warp.
- Decision needed: default engine after ear test, or Settings choice unchanged.
- Hardware proof: throwaway sample end-to-end route, output destination, duration, correct pad playback.
- Hardware measurement: each helper on same 30 to 60 second stereo loop at time factor 0.5, pitch-only 1.0, and 2.0.
- Hardware measurement: CPU, memory if available, sequence playback, Mirror freeze, encoder lag during render.
- Failure proof: empty pad, FLAC or MP3 source, very long sample, read-only folder, missing helper; each fails plainly with no silent fallback.
- Test gap: no helper route test, no duration or clipping assertion, no Warp payload test.
- Token estimate: 30,000 to 55,000 wiring and output route; 15,000 to 30,000 measurement and ear-test session.

Item 20, SMB and AFP hardware test
- Service routes exist for discover, saved servers, delete server, list, download, and copy-to-card.
- Saved servers live in settings.conf on card.
- Passwords are stored on card by decision and are not returned by public server JSON.
- SMB password uses temporary 0600 auth file deleted after run.
- AFP password answers prompt on stdin and is not placed in URL or argv.
- Discovery uses hand-written mDNS for SMB and AFP service types.
- SMB uses smbclient subprocess for share list, folder list, and download.
- AFP uses afpcmd subprocess over stdin for volume list, folder list, and download.
- Network tabs are read-only; no upload, rename, move, or delete route exists.
- Copy-to-card refuses protected destinations, refuses overwrite without confirm, snapshots before overwrite, downloads to temporary part file, then moves into place.
- Helpers are packaged with large library closure; hardware run is still unproven.
- Biggest unknown is network reachability from MPC Sample to LAN server through USB gadget and PC bridging or sharing.
- Perfect code can still fail if the unit has no route to the server.
- Dynamic loader and Samba runtime module closure can fail even if smbclient version command succeeds.
- No smb.conf is shipped or pointed to; workgroup, signing, guest, and protocol defaults need real server proof.
- AFP password prompt order and unsupported authentication methods can fail login or consume commands as password attempts.
- AFP paths with spaces are a trap because cd and get commands are not quoted like SMB commands.
- mDNS multicast may not cross PC bridge even when direct IP connection works.
- Manual server entry must work when discovery finds nothing.
- Large-file timeout, blocked request, and no progress or cancel behaviour need plain reporting.
- Password must never appear in log, API response, process argv, or error message during hardware test.
- Modified-time parsing can be offset by timezone; report plainly if visible.
- Card space and install size include about 69 MB mod/bin; ICU slimming remains unauthorised and must not be folded in silently.
- Hardware proof starts with route check: unit IP, server IP, PC bridging or sharing needed, no password in report.
- SMB proof: manual entry, share list, nested folder with spaces, download WAV, copy to card, hash check, load on pad.
- SMB proof: guest, username and password, wrong password plain failure, domain user only if used.
- AFP proof: manual entry, volume list, folder with spaces, download, copy to card, load on pad.
- Discovery proof: SMB and AFP discovery return real server or honest empty; manual entry still works.
- Read-only proof: server contents unchanged after browse, download, and copy.
- Failure proof: server unreachable timeout, share removed, overwrite confirm and snapshot, protected destination refusal.
- Long download proof: argv and log contain no password; Mirror and playback behaviour recorded.
- Test gaps: real binary, real server, real network, AFP spaces, large file, timeout recovery, LAN discovery.
- Token estimate: 15,000 to 30,000 test only; add 25,000 to 50,000 if AFP quoting, Samba config, module path, or discovery fixes are needed.

Item 21, device encoder and button behaviour
- Current plain PLUS and MINUS send track_nav.
- Item 21 changes plain PLUS to move selected step right and plain MINUS to move selected step left.
- Current SHIFT+PLUS and SHIFT+MINUS also send track navigation because shift is ignored.
- Item 21 changes SHIFT+MINUS to undo and SHIFT+PLUS to redo for WingmanQOL Song changes only.
- Current SHIFT encoder sends shift_encoder_zoom for bars across.
- Item 21 changes SHIFT encoder clockwise to next track down and counter-clockwise to previous track up.
- SHIFT encoder zoom is removed.
- Plain encoder still selects step or changes edit field.
- K3 still sends bars across values 4, 8, 16, 32, and 64.
- K3 label shows ZOOM while SHIFT is held; item 21 removes that label and keeps BARS ACROSS.
- No new SHIFT labels are added for undo, redo, or track navigation.
- Existing SHIFT labels ADD SEQ, DUP STEP, DEL STEP, and MUTE TRACK stay unless exact wording decision changes them.
- SHIFT encoder track movement reuses track navigation clamping from pad 1 to 16.
- Decision needed: clamp or wrap at row 1 and row 16.
- Decision needed: cross into next or previous bank at edge, or stay in current bank.
- Decision needed: SHIFT encoder applies in Arrange, list, and edit views, or Arrange only.
- Plain PLUS and MINUS move step needs service move-selected-step operation.
- First step MINUS does nothing; last step PLUS does nothing; selection follows moved step.
- Decision needed: playhead follows moved step new start bar or stays.
- Decision needed: move while playing allowed and clock behaviour if playing step moves.
- Decision needed: loop brace is bar-based, so moving steps changes brace coverage; accept or brace follows steps.
- New overlay verbs must be added to dirty-marking and autosave verb list or moves and undo will not save.
- Undo is the hard part: history lives only in Companion today.
- Service stores Companion undo history as opaque blob and never interprets it.
- Device edits never enter Companion history.
- Companion undo does not restore part mute, solo, or colour on the service.
- Device undo forwarded to Companion would fail when Companion is closed and is rejected.
- Recommended fix: service-side Song undo and redo snapshots for Companion and device mutations.
- Snapshot scope: steps, cell part mutes, colours, part mutes, part solos, part colours, loop, brace, selected step, playhead bar.
- History persistence format and migration from Companion history need plain decision.
- Decision needed: which mutations create undo entries: mute, solo, colour, BPM, volume, selection.
- Volume is a stock project file patch and may be outside Song-only undo scope.
- Current Companion undo scope is broader than decided Song-only scope and can send BPM and track volume changes.
- Service Song-only snapshots fix that scope leak.
- K3 decision needed: 64 bars across stays, or values return to 4, 8, 16, and 32.
- BPM display: Companion header shows BPM only when kit name exists; device Arrange status shows step and bar only.
- Overlay state has no BPM field; both duplicated overlay-state builders must change together.
- Decision needed: BPM means transport tempo, selected step tempo, or playing step tempo.
- Decision needed: BPM shown in device Arrange only, list view too, Companion always, or all three.
- Stored BPM can be stale if stock tempo changes outside WingmanQOL; report honestly unless stock tempo readback is proven.
- Edit-view footer text and PLUS/MINUS behaviour currently disagree; exact wording needs user decision.
- Mirror synthetic SHIFT combinations go to stock, not overlay commands, so Mirror SHIFT+PLUS can send stock redo while Arrange is open.
- Decision needed: Mirror buttons route through overlay commands while overlay is open, or difference is accepted and stated.
- Hardware proof: SHIFT encoder moves selection with no zoom change; plain PLUS and MINUS move step and selection follows; ends do nothing.
- Hardware proof: SHIFT+MINUS undoes device-made and Companion-made edits with Companion closed; SHIFT+PLUS redoes.
- Hardware proof: K3 changes bars across and label never shows ZOOM; BPM visible on Song entry without editing; no new SHIFT labels.
- Test gaps: overlay mapping tests assert old behaviour and must change; new tests needed for move ends, service undo and redo, K3 label, BPM overlay round trip.
- Token estimate: 20,000 to 30,000 mapping, K3, labels, BPM; 50,000 to 80,000 service undo and Companion rewiring.

Dependencies between items
- Items 1 to 4 share exact-part desired-state engine and bank-aware helper mute sequence.
- Item 2 depends on item 1 engine and solo scope decision.
- Item 3 depends on item 1 state sharing.
- Item 4 depends on step-boundary re-application in clock thread.
- Item 5 offset computation must agree with item 4 step-instance boundaries.
- Item 6 is mostly independent, except shared stop_all logic and autosave flush.
- Item 21 undo must capture items 1 to 4 mutations and step moves, or undo restores model without sound.
- Items 8 to 13 share exact 128-pad identity.
- Item 12 Warp depends on exact selected sample path from items 8 to 10.
- Item 13 depends on exact sample presence from items 8 to 10.
- Item 14 depends on overlay state, bank truth, and helper acknowledgement.
- Item 15 File redesign and item 16 double-click load share File explorer action handling.
- Item 16 depends on pad data refresh and Mirror truth after load.
- Item 17 sidecar hook interacts with item 16 load bind and item 18 volume patch save overwrite risk.
- Item 18 reload behaviour interacts with item 16 real load route and item 17 stock save hook.
- Item 19 depends on item 12 route completion.
- Item 20 depends on File page network tabs from item 15 not regressing.
- Duplicated overlay-state builders must stay consistent for mute dim, solo dim, BPM, bank rows, and Mirror batch.

Fake and modelled traps
- Dimmed mute row is not muted sound.
- Solo dimming is not solo sound.
- Sidecar persistence test is not audible mute proof.
- Song Position Pointer bytes sent are not stock exact-start proof.
- Synthetic Mirror Arrange is not device Arrange proof.
- Bank letter change is not bank data loading.
- Red trim shade is not waveform.
- Decorative ruler is not sample time or bars.
- Bright knob CSS is not disabled-state truth.
- Warp helper binary present is not Warp button route working.
- Warp progress without helper progress protocol is modelled, not real.
- File beige outer panel is not File redesign complete if explorer chrome stays dark.
- Companion model bind is not stock project load.
- Sidecar saved is not stock project saved.
- Volume file patched is not unit volume changed before reload.
- Backup file exists is not current backup proof.
- Helper version command success is not SMB or AFP server proof.
- Discovery empty result is not manual entry failure.
- Companion undo snapshot is not device undo.
- BPM displayed from model is not proven stock tempo readback.
- Progress, applied, live, and stale flags must match helper and device confirmation, not service hope.

Test coverage gaps
- No audible-route test for part mute, solo, or cell part mute.
- No bank-exact mute test with overlay bank different from stock bank.
- No solo-clears-mute test across service, Companion, device, sidecar, and undo.
- No cell mute step boundary, repeat, and loop test.
- No playhead offset, seek-while-playing, or loop-brace mid-sequence test.
- No timed physical double-STOP overlay test.
- No Companion component or visual regression test suite.
- No parsed project to Pad Sample name, path, waveform, and tile peaks test.
- No Pad Bank data-change test.
- No Warp start_sample_job to helper test.
- No FileExplorer double-click, dialog, restyle, or tab mapping test.
- No stock device load test.
- No rename-route sidecar hook test.
- No non-load read-open sidecar hook test.
- No damaged sidecar across stock save test.
- No gzip volume patch and reload test.
- No real SMB or AFP server test.
- Overlay mapping tests still assert old item 21 behaviour.
- Companion undo part-state restore gap is untested.

Scope size estimate
- Items 1, 3, and 4 shared engine: 60,000 to 90,000 tokens.
- Item 2 solo on top of engine: 20,000 to 35,000 tokens.
- Item 5 playhead offset: 40,000 to 70,000 tokens, plus hardware proof round.
- Item 6 double Stop: 15,000 to 25,000 tokens.
- Item 7 hide Tracks: 2,000 to 4,000 tokens.
- Items 8 to 11 Pad Sample data and layout: about 21,000 to 39,000 tokens shared.
- Item 12 Warp route: 12,000 to 35,000 tokens depending on output behaviour.
- Item 13 knobs: 2,000 to 4,000 tokens.
- Item 14 Mirror truth: 10,000 to 18,000 tokens.
- Item 15 File redesign: 10,000 to 18,000 restyle; 35,000 to 60,000 replace explorer.
- Item 16 project load: 4,000 to 7,000 model bind only; 30,000 to 60,000 or more real device load.
- Item 17 sidecar hook completion: 40,000 to 75,000 including hardware proof; more if rename hook needed.
- Item 18 volume proof and hardening: 12,000 to 60,000 depending on reload flow.
- Item 19 Warp measurement and ear test: 15,000 to 30,000 after item 12, plus wiring if counted there.
- Item 20 SMB and AFP test: 15,000 to 30,000 test only; 40,000 to 80,000 if fixes needed.
- Item 21 mapping and BPM: 20,000 to 30,000; service undo: 50,000 to 80,000.
- Consolidated items 1 to 21 estimate: about 360,000 to 620,000 builder and analysis tokens, excluding repeated hardware iterations.
- Estimate is not a scope decision and does not authorise splitting, deferring, or dropping items.

Builder prompt requirements
- Prompt is handed over as a text file, never placed in any repo.
- Prompt contains no gates or guards wording.
- Prompt contains no build, commit, push, package, install, reboot, or merge instruction unless exact go-ahead is given for that exact action.
- Prompt states exact base branch and head, including approved UI screenshots commit.
- Prompt states place of work, repo, branch, paths, and what will not be touched.
- Prompt includes items 1 to 21 in full, with no item dropped, deferred, phased, or labelled optional.
- Prompt includes root causes and exact files and functions from this analysis.
- Prompt includes approved screenshot paths for Pad Sample, Song Arrange, and File page.
- Prompt includes exact decisions already made and exact decisions still needed, without builder guessing.
- Prompt requires real, modelled, and placeholder status reported separately in full plain terms.
- Prompt requires fake controls to be removed or plainly reported, never kept as working.
- Prompt requires tests updated where old behaviour assertions conflict with decided behaviour.
- Prompt requires Companion, service, helper, overlay, Mirror, sidecar, and packaging effects to be reported together.
- Prompt requires settings keys checked for anything new and nothing filtered without approval.
- Prompt requires helper.power_evdev_match preserved and reported if changed.
- Prompt requires forward-slash zip entries, LF card text files, pins as hash, two spaces, plain relative path, no asterisk.
- Prompt requires card hashes verified against the zip itself and supervisor pin check run on the MPC Sample before install is reported ready.
- Prompt requires stored presets, live settings, settings.conf, supervisor.conf, TLS, logs, and backups preservation reporting for any install step separately authorised.
- Prompt requires hardware proof steps separated from code completion claims.
- Prompt must not authorise merge; merge requires the exact merge instruction.
- Prompt must not use git fast-forward.
- Prompt must state git identity exactly if commit is separately authorised.

Repo docs versus memory missing logged items
- Repo NEXT-BUILD last scope section is after 0.3.61 and does not carry items logged after 0.3.62 install.
- Items 1 to 20 need repo next-build append if log means repo file for every item.
- Item 21 is already in repo DECISIONS and NEXT-BUILD.
- Repo docs still carry synthetic stock Save sequence wording superseded by sidecar-only decision.
- Repo docs still carry Save Project saves stock plus sidecar wording superseded by sidecar-only decision.
- Repo docs still carry snapshot-before-stock-save wording that needs superseding under sidecar-only semantics.
- Deferred autosave group is in repo docs and memory but not in items 1 to 21.
- Deferred autosave group: project recovery copies, startup recovery prompt, autosave dot, Settings Log, Settings labels.
- Recovery copies decision: dated copies, default 20 kept, range 10 to 100, oldest deleted with log message.
- Startup recovery prompt decision: recovery or saved project choice, unsaved work priority, remembered project does not auto-load over unsaved work.
- Autosave dot decision: Companion only, far-left top header, 8 pixels, amber writing, green success one second, red unresolved failure surviving restart, hover rules, no percentage.
- Settings Log decision: labelled Log, newest 500 dated messages, survives reload, restart, and reboot.
- Settings labels decision: Timing in between autosave; Idle time before autosave, for crash recovery; Number of recovery copies to keep before overwrite.
- Deferred autosave group estimate if added by user decision: 80,000 to 140,000 tokens.
- Narrow layout is deferred in repo docs and memory, not optional, and not in items 1 to 21.
- Remote Screen Share Audio routing option is logged as future enhancement and not in items 1 to 21.
- USB host mode after all phases is logged future scope and not in items 1 to 21.
- Mirror direct SHIFT-function buttons need reconciliation against shipped direct SHIFT strip before being listed missing.
- Companion does not stay on Song after SHIFT+PAD12 with Follow on remains unverified in memory and may overlap item 14.
- Read-only demo sidecar fallback location remains paused and must not be re-asked unprompted.
- Physical checks with no completion recorded: SHIFT+B1 overdub toggle, Mirror pad tap, hardware SAMPLE SELECT screen.
- Mirror unproven areas: persistence after Remote Screen off and on, coexistence with official viewer, frame rate, CPU, audio stability while viewing.
- File page folder Rename, Copy, and Move were claimed fixed earlier but not verified in this analysis.
- Song walk decisions after the repo docs point may exist in chat and memory only; Load Step Sequence repeats and tempo choice remains a docs-completeness gap if still unchosen.
- ICU library size inside mod/bin remains unauthorised slimming scope and must not be folded into item 20 silently.
- Source offer at bottom of Settings needs shipped-state verification before being listed missing.
- PAD BANK hold-and-choose is hardware-proven and must not be re-added as missing.
- First encoder turn swallowed was fixed earlier and must not be re-added as missing.
- Reboot B2 code was removed and verified gone; it must not reappear in any pending list.
- NEXT-BUILD is chronological with superseded sections; pending list must use latest section plus memory tail, not whole-file grep alone.

Decisions needed before builder prompt
1. Mute flash accepted or suppressed, and mute latency accepted or timing proof required.
2. Part mute scope, Song stop restore behaviour, and mute while stopped behaviour.
3. Solo scope, mute-on while soloed, solo-off mute state, and cell mute precedence.
4. Legacy cell mute migration statement.
5. SHIFT+MUTE status wording and empty-row behaviour.
6. Playhead exactness level, seek behaviour, long-sample behaviour, and loop brace behaviour.
7. Double Stop window, ringing-sample stop-all, triple press, and Companion preview behaviour.
8. Tracks fallback page.
9. Pad Sample musical track scope, sample name meaning, layered pad rule, and path root handling.
10. Waveform resolution, empty-state wording, and ruler behaviour.
11. Pad tile label click behaviour and peak concurrency behaviour.
12. Pad Bank browse-only or device bank change, pad click behaviour, unknown bank first display.
13. Pad grid minimum size, shrink order, and label click behaviour.
14. Warp output, naming, backup, original BPM source, semitone bake, trim region, and Wingman DSP engine.
15. Empty-sample knob and Warp button disabled behaviour.
16. Follow-unit-off device Arrange behaviour, pending Mirror wording, and popup-state open behaviour.
17. File tab mapping, Servers protocol choice, preview placement, narrow Inspector behaviour, and dialog restyle scope.
18. Double-click project surface, real device load requirement, network project behaviour, and Enter or context-menu inclusion.
19. Sidecar-only label and result wording, Seq Record button fate, trigger code removal, damaged sidecar rule, and post-save message.
20. Volume reload behaviour, backup policy, warning wording, and same-pad-everywhere hint wording.
21. Warp render-time acceptance, playback glitch acceptance, and default engine after ear test.
22. SMB and AFP server details, network route, progress or cancel requirement, and ICU slimming only if separately authorised.
23. SHIFT encoder clamp or wrap, bank crossing, and view scope.
24. Move-step playhead, playing-state, and loop brace behaviour.
25. Undo entry scope, history migration, and redo clearing rule.
26. BPM meaning and display places.
27. K3 64 bars across stays or not.
28. Mirror SHIFT button routing while Arrange is open.
29. Deferred autosave group and narrow layout inclusion or continued deferral by explicit user decision.
30. Builder choice, version number, scope order, and exact go-ahead.

Recommended next action
- User decides the open choices one at a time, or names which decision to take first.
- Muse then prepares one consolidated scope file and builder prompt text file with items 1 to 21 and any explicitly added missing logged items.
- Repo log append, build, commit, push, package, install, reboot, and merge each wait for exact go-ahead for that exact action.
