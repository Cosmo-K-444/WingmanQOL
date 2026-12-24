# BUILD SPEC

- Recorded 25 Dec 2026.
- Neutral voice record for builders.
- Next-build item 23 removes SMB and AFP completely. Older SMB and AFP scope in this record is superseded and must not be built.
- Stock Save final route is SampQOL route, File page Save sidecar only. Older synthetic stock Save wording is superseded.
- No build starts from this record alone.

# WingmanQOL — approved build specification

The page, control, gate, and route decisions project owner approved on 17–18 Dec 2026 for the 0.3.34/0.3.35 builds, kept as the reference for what the companion should contain. Current version and pending choices are in `~/memory/topics/wingmanqol.md`. Open this file before writing a builder prompt or checking a build against the approved scope.

Source limits for every page: SampQOL is study/manual/method reference only, no copied code. DFOS is public manual/video/screenshot reference only — never decompile DFOS or copy its code; project owner provides reference if public material is not enough. No extra global button maps beyond those project owner decided. When asking project owner to decide scope, include the SampQOL and DFOS enhancement options for consideration; do not decide optional scope or implementation order for him.

## Sidebar and page placement

- Follow Unit button at the top of the left panel, same behaviour as before; no page/popup status text, SampQOL page-return, or DFOS Look/Full modes added.
- Order: Song, Tracks, Sample, Sequence, Mixer, Pad FX, Chop, Sample Select, Sample Record, Seq Record, File, Routing, Mirror, Phase 3, Settings.
- Browser content is the File page. Tuner and Metronome live in Settings (supersedes the earlier move into Phase 3).
- Phase 3 page is status only: items 1–8 shown as real/model/placeholder, no duplicate editing controls. Editing controls moved to their proper pages: track selection/loop/fades/probability to Tracks (probability also Sequence); quantize/humanize/spread to Sequence; Song steps/clear/quick add/tempo to Song; sequence names to Sequence+Song; mutes to Sequence/Tracks/Seq Record; automation to Tracks/Mixer/Pad FX/Seq Record; PAD BANK to Mirror/Tracks; scale/key and click/count-in to Settings. The sidebar keeps Phase 3 status until project owner decides to remove it.
- Phase 3 UI lesson: there is one Phase 3 page with status items 1–8, not eight separate panels. Check the actual UI before writing test steps; Muse wrongly assumed separate panels once and project owner corrected it.

## Pages

### Song

- Mimics DFOS song mode from project owner description and the adopted mockup: song steps across the top with sequence/repeat/tempo/loop brace, 16 track lanes down the side, coloured playing blocks, silent dashed blocks, left-to-right song time. Horizontal piano-roll-style arrangement of sequences.
- WingmanQOL overrides the stock SHIFT+PAD 12 Song trigger to open Wingman Song mode. Do not add DFOS extra button maps outside Song mode (no STOP+PAD 5, no SHIFT+SAMPLE Arrange trigger).
- Inside Song mode on the device, use the DFOS physical controls: B1 add/insert, B2 delete/loop, minus/plus move/select, ERASE clear/silent track, K1 sequence/loop start, K2 repeats/loop length, K3 loop-once/bars/section, SHIFT+encoder repeats/zoom, SHIFT+K2 step tempo, pads Quick Add, PLAY/STOP, PUSH open/edit, SHIFT+B1 build into sequence, SHIFT+minus/plus undo/redo.
- Companion Song page has both DFOS-named buttons (Add/Delete/Duplicate/Move Left/Move Right/Clear All/Sequence/Repeats/Tempo/Loop/Section/Play/Stop/Undo/Redo — Song-page controls; header Play/Stop were later removed, see Song walk decisions) and direct Arrange editing (click step to select, drag step left/right, click block to silence track, drag loop brace, type repeats/tempo).
- SampQOL Clear All/Quick Add/names/tempo-per-row considerations stay recorded. Song edits must use a real unit hook, not a companion-only/model-only route (project owner, 18 Dec 2026: "no, build unit hook for next build").

### Tracks

- Keeps Timeline, Track View, Sequences/Song/Mutes, Pads, plus SampQOL (rows/zoom/selection/copy-paste/part-bar loop/fades/probability-zero/duplicate/explode/names/colours/recorded and per-sequence mutes) and DFOS (track types audio/MIDI/keygroup/plugin, audio regions, MIDI clock, Track Mute, grid/automation) enhancements.
- Device: encoder select, SHIFT+encoder zoom/selection end, K1/K2 loop/fades/region, K3 probability, B1 loop, B2 duplicate, B3 explode, PUSH rename/grid, MUTE+pad mutes, SEQ+pad track select, fader automation, ERASE+fader clear lane.
- Companion: click rows/notes/grid/mute blocks, drag selection/loop/fades/regions/automation points, sliders/number boxes, Copy/Paste/Duplicate/Explode/Loop/Clear Lane buttons, name typing, colour swatches, type dropdown, MIDI clock toggle/offset. Probability 0 is silent. Explode and Clear Lane confirm.

### Sample

- Keeps Sample+Pads plus SampQOL (128 slices/tap/threshold/regions/Link/extract/Sample Tail/stems/transient/auto-assign/warp/pitch-tempo/transient quantize) and DFOS (browser/pool/process/stem splitting/audio regions/sample jobs/plugin-instrument handling).
- Device: SHIFT+encoder zoom, K1/K2 trim/loop/warp/pitch, K3 threshold/tail/sensitivity/strength, B1 slice/assign/jobs, B2 chop/extract/detect/apply/cancel, B3 link/stem/process/instrument, pads tap chop/destination, SAMPLE SELECT browse, PUSH load.
- Companion: waveform drag trim/loop/regions, click to add slice, sliders/number boxes, Chop/Detect/Assign/Extract/Apply/Load/Cancel buttons, stem/process buttons, search/file list, instrument dropdown. Destructive process confirms; jobs show progress/cancel.

### Sequence

- Keeps Sequence, Quantize/Humanize/Spread, Sequences/Song/Mutes, Automation, Pads, plus SampQOL (Step Edit Pad/Track, RecQ strength/swing, Humanize, Spread, per-sequence/recorded mutes, Song Clear/Quick Add/names/tempo, automation erase) and DFOS (quantize strength/window/humanize velocity, Chance/Grid/locators, Song/Arrange/Capture/silent tracks, mute/solo moves, range/bar automation).
- Device: pads/PAD BANK sequence select, K1 bars, B1+encoder BPM, K2 Q, K3 swing/chance/spread, B3 RecQ, SHIFT+K2 strength, SHIFT+K3 window, B1 humanize/locator, PUSH step/grid/rename, SEQ+pad track, MUTE+pad mutes, SHIFT+MUTE+pad solo, ERASE+pad silent context, ERASE+encoder automation range, B2 erase/bar, SHIFT+SEQ RECORD recall.
- Companion: sequence grid/bank tabs, bars/BPM/Q/swing/strength/window/humanize/spread/chance controls, click/drag grid, locator/recall/quick-add buttons, mute grid/lane, solo buttons, automation range/bar erase confirm. Chance 0 is silent.

### Mixer

- Keeps Mixer+Pads plus SampQOL (inserts on pads/tracks/8 submix/master, 4 slots, routing, master slot management, Channel/Pad strip mixers with meters/vol/pan/output/mute/solo, mute groups, Multi Select, rename/colours, Kill EQ automation) and DFOS (Track/Pad mixer, sends/returns/inserts/master/mastering, recorded moves/point/clear/shapes, Read/Off/Add/Touch/Latch, silent tracks/mute-solo writing). F43 mastering is not added.
- Device: encoder/pads strip select, K1 volume/colour, K2 pan, K3 send, fader selected strip/automation, MUTE+pad mute, SHIFT+MUTE+pad solo, B1 insert/group/mode, B2 submix/send/Kill EQ, B3 output/master/shape, PUSH rename/insert edit, SHIFT+pads multi-select, ERASE+fader clear lane.
- Companion: faders, pan/send knobs, meters, mute/solo buttons, output/submix/effect/shape dropdowns, 4 insert slots, return strips, group assign, shift-click multi-select, rename/colour, Kill EQ buttons, automation lane drag/clear confirm, Read/Off/Add/Touch/Latch buttons, Record Mutes toggle.

### Pad FX

- Mirrors the PAD FX button/screen plus SampQOL (PAD FX opens Mixer, inserts pads/tracks/submix/master 4 slots, master slot hide/remove Pad FX/Flex Beat/Color Comp/Knob FX, Knob FX hold/bypass/hide, extra inserts, Pad FX Fixed fader amount, plugin inserts/Knob FX, print Pad/Knob FX) and DFOS (sends/returns/inserts/master, recorded FX automation moves/point/clear/shapes, Read/Off/Add/Touch/Latch). F43 macros/XY/snapshots/mastering remain rejected unless project owner re-adds them.
- Device: PAD FX+pads select/stack, pressure/K1 amount, B1 latch/insert/plugin/mode, SHIFT+PAD FX Flex Beat, B2 Mixer/submix/hide/bypass/Fixed/return, B3 master/hide/print/shape, KNOB FX select, K1–K3 params, K3 send, fader Fixed/automation, ERASE remove/clear.
- Companion: FX grid/chips, amount slider, latch/hold/bypass/hide/Fixed toggles, insert slots/dropdowns, submix/master slots, hide checkboxes, plugin dropdown/edit, print destination picker with confirm, send/return, automation lane drag/clear confirm, shape/mode buttons.

### Chop

- Keeps Chop+Pads plus SampQOL (128 slices banks A–H, tap/threshold/regions, Link, extract/remap, playback lights, manual chop, settings, transient/auto-assign/warp/pitch-tempo/transient quantize) and DFOS (browser/pool/process, stem-before-chop, audio regions/sample jobs, Arrange/Clip Matrix chopped parts).
- Device: pads source/tap/slice, SHIFT+encoder zoom, K3 regions/threshold/sensitivity/strength, B2 chop/extract/detect/apply/cancel/send Song, PAD BANK+pads 128 slices, encoder slice/region, K1/K2 slice trim/warp/pitch, B3 Link/process/stem/send Clips, B1 remap/settings/assign/jobs, SAMPLE SELECT/PUSH source load.
- Companion: waveform click/drag, bank tabs/slice grid, sliders/boxes, Chop/Detect/Assign/Extract/Apply/Load/Cancel/Send buttons, remap drag-drop, playback highlight, jobs list. Overwrite confirms.
- Chop detect failure: error only, "Sample fetch failed. Chop detect did not run.", Retry button, previous real slices unchanged, no model slices.
- Slice auto-assign dispatches banks B–H to the unit; the bank-A-only model limit is removed.

### Sample Select

- Mirrors SAMPLE SELECT without SHIFT: file browser with 16 pads, SampQOL preview/filter/remember/fader/hide autorun/Load Kit/preview/Home Folder, DFOS browser/pool/tags/FLAC-MP3/expansions-kits/process jobs, plus warping for BPM and semitone adjust.
- Match Key: detect/show sample key, selected target note picker, autowarp pitch to match the selected note, show the semitone change before load/apply.
- Device: SAMPLE SELECT open, pads target, encoder browse/preview, PUSH load/apply, fader preview volume, B1 filter/hide/sort/tags, B2 remember/Load Kit/expansions/kits/recent, B3 Home/pool/process/Match Key, K1/K2 warp BPM, K3 semitone/target note, SHIFT+PUSH load bank.
- Companion: target pad grid, folder tree/file list/search/tabs, preview play/stop/volume, filter/sort dropdowns, remember/home/hide toggles, Load/Load Kit/Load Bank confirm, pool/tags/expansions/kits, process jobs, BPM boxes/warp toggle, semitone box/slider, Match Key target note picker/detected key/semitone change/button. Autorun hidden by default.

### Sample Record

- Mirrors SAMPLE RECORD plus SampQOL (Input FX 3, To Seq, Looper merged passes, Rear+USB, STOP stays, input volume monitor/record, resample one pad FX print) and DFOS (4-loop looper, audio tracks 10 min, skip-back 40 s, looper metronome/count-in, Flatten/skip-back).
- Start follows stock: SAMPLE RECORD arms, PLAY starts. The companion button label is "Sample Record", same as stock, not "Arm"; armed state may show as status. Do not use B3 Record as start.
- Device: SAMPLE RECORD arms, PLAY starts, B3 Stop/To Seq/Flatten/Keep, STOP stays on page, K1 source including Rear+USB, K2 length/monitor volume, SHIFT+K2 record volume, K3 threshold, pads target/loops, B1 monitor/looper/discard/count-in, B2 Input FX/resample/audio track, SHIFT+SAMPLE RECORD skip-back, SHIFT+TAP TEMPO click.
- Companion: "Sample Record" button, Play/Stop, source/length dropdowns, threshold/monitor/record sliders, meter, target pad grid, monitor toggle, 3 Input FX slots, To Seq, looper lanes/merge, resample pickers, audio lane, Skip-Back, metronome/count-in, Flatten/Discard/Keep confirm where overwrite/discard.

### Seq Record

- Mirrors SEQ RECORD plus SampQOL (recorded pad/track mutes, Track Mute stays open under SEQ RECORD, pad FX automation recording, per-sequence mute recall) and DFOS (click Off/Record/Play, count-in Off/Record/Rec+Play, recorded automation moves/point edit/clear/shapes, Read/Off/Add/Touch/Latch, mute/solo recorded moves).
- Device: SEQ RECORD arms/stops recording, PLAY starts, STOP stops playback, SHIFT+B1 overdub-new-track toggle with SHIFT hold showing the toggle, MUTE+pad recorded mutes, SHIFT+MUTE solo moves, PAD FX/K1 automation, SHIFT+TAP TEMPO click, SHIFT+PAD4/B1 count-in, K1–K3/fader automation, encoder point, ERASE+fader clear, B3 shape/RecQ, B1 automation mode/count-in, SHIFT+SEQ RECORD recall, NOTE REPEAT+B1–B3 rate.
- Companion: "Seq Record" button label, Play/Stop, overdub toggle default off, new track status/name/undo/save snapshot status, Tracks-full popup with 3 choices plus device overlay B1/B2/B3, record mutes/Pad FX/mute-solo toggles, mute grid/lanes, click/count-in dropdowns, automation lane drag/clear confirm/shape/mode buttons, Recall, RecQ, Note Repeat rate.
- Overdub into new track: every overdub pass containing recorded notes moves to a new track; an empty pass creates none. The new track starts with empty pads/program, name is copied name plus number, undo follows stock undo-last-action, extra tracks save in both the WingmanQOL sidecar and the stock project with an automatic snapshot before stock save. When tracks are full, ask on screen — companion centre popup (Keep recording current track / Stop recording / Create new sequence) plus unit overlay B1 Keep current, B2 Stop, B3 New sequence; no overwrite choice; recording continues until a choice unless Stop.

### File

- Browser content plus SampQOL (sidecar/snapshots/kit listing/project-data saving/stock track1 warning) and DFOS (browser/pool/process/project interchange partial/stem/sample jobs/web console file handling).
- No separate "Save Wingman Project Data" button. "Save Project" saves both the stock project and WingmanQOL extra data (sidecar/snapshots/overdub tracks/Song data/project-linked settings), automatic snapshot before stock save, matching the SampQOL public method: normal Save Project, mod data in a sidecar/project-data file stock ignores, copy the full project-data folder.
- Device: encoder browse/preview, PUSH open/load/rename, B1 Card/sort/filter/jobs/new folder/hide, B2 Internal/import/copy/move/kits/project, B3 export/sidecar/snapshot/pool/process/stem, ERASE delete confirm, SHIFT+PAD16 Save Project, B3 Do It, folder B3 Save.
- Companion: real unit folder tree/file list, Card/Internal/Sidecar/Pool/Kits tabs, search/sort/filter, preview, Load/Import/Export/Copy/Move/Rename/Delete/New Folder, snapshot restore confirm, Save Project saves both, stock track1 warning, project interchange partial warning, stem/process jobs, upload/download, path-guard blocked message, hide system default on. Real unit file list only, no mock files/upload.
- Read card plus internal user area; write only the WingmanQOL folder, project sidecars, and a chosen import folder on card or internal user area; block stock system, root autorun, and internal system writes.
- Delete is DFOS-style Trash, never permanent; confirm shows count/size/Trash path and the restore route; loaded project folder and its parents refuse; system/root autorun/internal system blocked.
- Known 0.3.36 fault: folder rows had only open + Trash, no Rename/Copy/Move for folders (files had them). The 0.3.37 report claims this fixed (user folders get all four, protected system folders hide all four); not yet verified by Muse.

### Routing

- Keeps the Routing panel plus SampQOL (pad routing track/submix/master/USB, mute groups, per-track MIDI channel, MIDI Learn, Input FX/To Seq/Looper/Rear+USB, monitor MAIN VOLUME) and DFOS (MIDI tracks/clock/monitor, sends/returns/inserts/master, MIDI Learn 64/macro, audio track I/O). Remote Screen Share Audio stays a logged future option unless project owner changes it.
- Device: PAD FX B3/K3 out/USB, B2 submix/clock/loopback/audio input, B3 master/monitor/audio output, Mixer K2 mute group, SHIFT+K3 MIDI channel, SHIFT+PAD6 MIDI Learn, B1 learn/macro/type/direction/preset, SAMPLE RECORD SHIFT+B2/B2/B3/K1 input routes, MAIN VOLUME monitor, SEQ+pad MIDI track, K3 send, encoder return, K1 buffer/clock/return volume.
- Companion: route/submix/USB/MIDI channel/input/clock/audio/direction/preset/buffer dropdowns, master/monitor/clock/loopback toggles, mute group assign, MIDI Learn 64 list/macro targets, Input FX slots, To Seq, looper route, monitor slider, MIDI monitor list, send knobs, return/master strips, insert slots, feedback warning.
- Both-ways routing allowed; loopback allowed with warning/confirm; stop the route if a feedback loop is detected.
- Feedback-loop detection (approved 18 Dec 2026, spec `VM working file`): three layers — route-graph cycle check, level-growth check, narrowband howl check. Stop when 2 of 3 signs agree, or sustained clipping while a cycle is active; never stop on narrowband alone; missing level/audio data shows partial/unavailable status and logs the reason, no silent fail. Audio source route: helper audio tap first, meter/state fallback for the level layer; route stop via existing routing state first, model-only until the unit hook is real, with the unavailable reason stated honestly until the feed is live.

### Mirror

- Current content only: Mirror, Inspector, Direct SHIFT, LED states. No SampQOL/DFOS Mirror enhancements; F31 screen-text blind mode remains rejected.
- Companion: click pads/buttons, SHIFT lock/hold, Direct SHIFT buttons, SHIFT+PAD not blocked, PAD BANK tap/direct A–H, last known bank letter while stale with no flicker to A, drag K1–K3/encoder/fader, Push/minus/plus, popup/mode/overlay follow last known, Remote Screen image, password-missing blank with the exact message and device Settings steps, no companion password entry, disconnected blank "Disconnected" with Connect at top only, Follow Unit at sidebar top.

### Settings

- Keeps Settings plus SampQOL (grouped settings, shortcut remap, Fader Overrides, MIDI Learn list, Auto Key/Count-In/Mute Type/Home/Template/Quick Add/Time Sig/FX lists/Erase All, takeover Pickup/Scaled/Instant, survive updates/snapshots) and DFOS (MIDI Learn 64/macro, click/count/automation settings, track/Song/Arrange/Browser/Pool/Process settings, web console modes). Tuner and Metronome are Settings content.
- Device: SHIFT+PAD8/B2 settings groups, B1 shortcuts/learn64/track, SHIFT+PAD9/B2 fader overrides, SHIFT+PAD6 MIDI Learn, B2 macro/automation/Song/count-in start, Tuner SHIFT+PAD7/B2 Key/B3 Auto/Save, SAMPLE Tune SHIFT+K1 root, B3 scale/snapshot/browser/process, SHIFT+TAP TEMPO/K1/K3 metronome, SHIFT+PAD4 count-in, K2 count bars/time sig, encoder Home/Template.
- Companion: grouped settings, shortcut/fader/MIDI learn lists, Auto Key/detected key, real tuner needle/note/cents/Hz, root/scale pickers, metronome mode/sound/preview/volume/rate, count-in mode/bars/start, mute type/home/template/quick add/time sig, FX lists order, Erase All confirm, takeover dropdowns, backup/snapshot restore confirm, defaults panels, console mode, service/HTTPS toggles default on with no HTTP fallback, helper/popup-read status/toggle, MIDI auto-detect labels, Remote Screen password status only, stale-tab warning.
- Real tuner and real audition sample audio; no placeholder tone or model tuner values. Stock MIDI settings are auto-detected; no manual four-tick checklist.

## Test-only button colours and Debug Black Box

- Temporary, for project owner testing only, removed in later builds when he says: SampQOL-based companion buttons purple, DFOS-based yellow, overlap teal.
- Debug Black Box approved for 0.3.34: crash log, last 500 actions ring buffer, companion error catcher, service/helper health, device state snapshot, audio dropout counter, slow-action timer, source-colour button ID in log, build fingerprint, one-click bug bundle, safe recovery reload/service restart, previous crash banner.
- Crash dump: WingmanQOL service/helper minidump plus stack trace; stock crash marker/last action/state only; no full core dump, no stock memory dump; keep last 5 dumps; symbols with the build package; no password/token/project audio in logs or bundle; logs stay on the unit until download; debug does not block functions or add gates.

## Gate decisions (17 Dec 2026)

project owner standing instructions: no proving/proof/hardware-proof gates, proof phases, prove-first steps, or unknown-blocking labels; no adding gates without his knowledge and approval; Muse's stance is to move the project forward, not block or hold it back. Build listed scope in one consolidated build, report real/model/placeholder status plainly, test the finished build.

Removed in the next build: SHIFT+PAD block; SHIFT+button unmeasured-combo block; visual-only Mirror controls block; guarded-keys block (ERASE/SAMPLE RECORD/SEQ RECORD/SHIFT+NOTE REPEAT); PAD BANK limits (SHIFT+PAD BANK and held pads 9–16 refusal); Phase 3 stock-facing model-only/`applied:false` gates and the earlier-panels model-only banner; Capture/Confirm proving UI and the auto-confirm harness gate (SHIFT+PAD refusal, unmeasured refusal, unknown verdict workflow); device sequence flash refusal (send the device flash route); Reboot B2 code entirely; feature-registry unpinned/all-hooks gate; obsolete docs proving wording (MODEL-ONLY, UNKNOWN, guarded, refused, "not measured" where facts are known — PAD BANK capture facts are known); hardware-verify-pending labels (replace with plain sent status); popup/mode/overlay unknown fail-closed (keep last known state, update when a fresh ID returns); all mock state and mock mode code; HTTP fallback.

Kept: helper enable/synthetic flags default-off in zip settings (project owner preserved card settings turn them on — see technical file); firmware fingerprint fail-closed; heartbeat watchdog and held-action lease (on disconnect release held controls immediately, stop heartbeat timers, hide heartbeat warnings on the disconnected screen); unknown surface identity refused (table-only identities); routing helper pairing/placeholder gate; decoy protection inactive/fail-closed; stale companion tab warning with hard-reload instruction; service destructive-confirm gate (companion click sends confirm automatically, MCP/manual API destructive commands require explicit confirm, extra popup only for project delete/clear all); automatic snapshot before multi-track stock save (warning/block only if the snapshot fails); path/write guard; duplicate supervisor/stock guard; automation lane auto-create/select with point on click; numeric range clamping and identity check against real unit state with warnings; UI disabled only for a truly impossible action with the reason shown.

Disconnected companion: totally disabled, shows simply "Disconnected", only a Connect button at top usable, no mock state/mode, auto-reconnect every 4 seconds behind the disabled screen, full-state poll 1 s and bank poll 250 ms while connected with timers/event stream/held lease torn down on disconnect. A connected command failure rolls back the local change to the previous unit state, shows a warning, and stays connected unless the connection itself failed. Remote Mirror stale/disconnected shows blank and "Disconnected", no placeholder or stale frame. Keep the normalize fallback while connected, remove mock wording/defaults from types, and use neutral empty defaults when disconnected. Service and HTTPS default on with Settings off switches kept; unreadable settings default on with a log warning, never an HTTP fallback.

## Route boundaries and engine decisions (18 Dec 2026)

- Route boundaries approved: stock button route where the stock screen works; direct in-process hook where the companion must edit real data; sidecar only for WingmanQOL-only data stock cannot store; model-only labelled honestly. The builder prompt states the boundary per page/control before the build. Items 3–12 (Tracks, Sample, Sequence, Mixer, Pad FX, Chop, Sample Select, Sample Record, Seq Record, File rename/delete/move/import/export) all follow: analyse the route first, flag before build, build the unit hook in the next build, sidecar only for WingmanQOL-only data, real/model stated plainly, no optional/gate.
- Stem/process/warp engine: Muse researches options first and recommends, project owner decides; the builder does not choose or guess. Decided: warp main engine Rubber Band, Signalsmith fallback, R2 unit default, R3 PC/high-quality, simple process WingmanQOL DSP. Stems: on-unit user chooses Spleeter or HT-Demucs, both models included, licence notes in prompt/notices not a progress block; companion offers Spleeter, HT-Demucs, SCNet, Open-Unmix.
- Kit/expansion: Muse researches formats first, recommends, project owner decides scope. Decided: all kit layers kept (velocity/cycle/random/stack) with layer data in the sidecar, no silent drop; missing files load partially with missing pads marked empty and a report, no silent old sample; `.xpn` support unpack/list/load plus extracted folders, no redistribution of user expansion files; keygroup-to-pads mapping with confirm/sidecar zones; demo `.sxq` preview and load sequence choice with confirm/snapshot; expansion scan covers EXPANSIONS plus Kit Home plus current folder, internal factory Kits read-only where allowed.
- FLAC/MP3: native stock load first; companion/service decode for preview/waveform/chop/key/Match Key via dr_flac/dr_mp3; fallback transcode to WAV; stock Save Project writes WAV ProjectData and the sidecar records the original source.

## Builder prompt requirements

- Pre-builder analysis rule (18 Dec 2026): project owner: "you have to run analysis first before pushing to builder. flag it before build even starts". Before any builder prompt, Muse analyses the exact unit routes/hooks/data paths for the listed controls, flags missing routes/blockers to project owner before the build starts, and includes route specifics in the prompt. The builder must not be first to discover decision-needed unit-command gaps during the build. The 0.3.34 build suffered exactly this: the prompt condensed the page tables instead of giving the full approved tables, so OpenCode reported decision-needed controls. The exact tables file for the fix build: `VM working file`; combined fix prompt: `VM working file`.
- Decision-needed controls state the exact missing route; Muse reviews and recommends a route; project owner decides only behaviour/scope-changing route choices; no removal, optional labelling, or gate.
- Companion mockup folder/design reference code is removed.

## Song walk decisions 8–24 and pending Load Step (18 Dec 2026)

Decisions 8–19 are written in GitHub documents (`docs/ANTIGRAVITY-HANDOVER.md`, `docs/handover/SONG-UI-ANTIGRAVITY-WORK.md`, `docs/handover/SONG-UI-UNKNOWN-BLOCKS.md`, `docs/handover/SONG-UI-VERIFICATION.md`, review branch head `3ff01fb` 18 Dec 21:15 SGT, items 1–19 + Mirror replica unchanged + item 20 repo-desync): 8 Choice C undo/redo every companion change; 9 Choice C cell mute in song sidecar, whole-track M/S with sequence, duplicate copies cell silences; 10 Choice A match DFOS loop brace, whole-song Loop/Play Once, per-step Loop/Once meaning removed; 11 Choice C1 click ruler/cell places playhead and jumps playback there immediately; 12 Choice A per-step tempo in sidecar, whole-song loop/brace; 13 migration after launch only, do not ask before launch; 14 Choice A remove Song Export control only, route stays; 15 Seq section place decide later, Antigravity must not decide; 16 Choice B Component Kit in companion code; 17 recreate kit from current controls plus added controls, horizontal and vertical sliders separate, sliders and knobs included; 18 Choice A keep current narrow behaviour, Stitch narrow later; 19 Choice A apply DESIGN in companion and repo record, danger red `#C62F36`, offline fonts, Mirror replica untouched.

Decided in chat only after 21:15 SGT 18 Dec, not yet written to GitHub, no go-ahead yet to write them: item 21 Choice A Song play icon plays whole song from placed playhead (whole-song Loop/Play Once and loop brace apply), header Play/Stop removed (“remive the play stop controls in the header” [sic], superseding Stitch Director row 2); item 22 Choice B Add step at playhead, inside a cell whole cell and later cells shift right, song grows, no split/replace, empty song Add makes first step; item 23 Choice A Duplicate copies all step fields with new step identity (sequence, repeats, per-step tempo or sequence-tempo choice, cell silences), whole-track M/S and volume stay with sequence; item 24 Choice A Clear All confirm exactly “Clear the whole song chain?”, clears arrangement only, cancel keeps song, undo restores, Delete removes one selected step only and undo restores it; left-click Arrange cell Choice A selects step, editor/Inspector show it, playhead moves to clicked bar, playback jumps if playing, right-click/long-press cell mute and M whole-track mute unchanged; duplicate copy immediately after original; Song play icon becomes Stop while playing, header Play/Stop stay removed; playhead snaps to nearest bar start for ruler/cell click, Song play start, Add/Load Step at playhead, click jump during playback; dragging a step carries all step settings and identity, insert at target, no swap, whole-track M/S/volume/sequence content stay with sequence, loop-brace movement on drag not decided — do not guess.

Pending since 21:31 SGT 18 Dec: Load Step Sequence new-step repeats and tempo — A repeats 1, sequence tempo; B copy selected step repeats and tempo; C popup asks first. project owner has not chosen. Still open: remaining Load Step pieces (cell silences for new step, selected step after insert, empty song, playhead at end, playing/stopped, order of add/select/open/fake SHIFT+SEQ, failure wording and rollback, end page).
