# WingmanQOL decisions — 18 Dec 2026

This document records Kramer decisions for next WingmanQOL build.
No merge into main until Kramer says exact words: merge into main.
No optional scope or implementation order decided by Muse, Gemini, OpenCode, or subagents.
No proving gates. No adding gates without Kramer knowledge and approval.
Zero brief mode. Plain layman explanation. Buttons for decisions.
Builder prompt must include exact page tables, exact route per control, sidecar fields, confirm rules, failure messages, real/model/sidecar/placeholder/unavailable reporting.
No generic decision-needed label without exact evidence.

## Route boundaries

- Stock button route where stock screen works.
- Direct in-process hook where Companion must edit real unit data.
- Sidecar where stock cannot store Wingman data.
- Model-only labelled honestly, never called real.
- Song: stock buttons open/select/insert/remove/play/stop/export; sidecar DFOS Arrange; direct hook Companion Arrange to unit; overlay/input hook device DFOS controls. Override stock SHIFT+PAD 12 only, no extra button maps.
- Tracks: direct hook timeline notes/copy/paste/duplicate/explode/grid/probability/fades; stock data mutes/automation where evidenced; sidecar colour/selection/type/audio regions/layout.
- Sequence: stock buttons Rec Quantize/Time Correct/Q/Swing where state known; direct hook strength/humanize/spread/chance/bars/BPM/name/tempo/locators; sidecar transform settings/capture/recall/silent marks.
- Sample: real file fetch waveform; direct hook trim/loop/load/assign/slice assign; sidecar regions/slices/tail/warp/job history; engine stems/warp/process as decided below.
- Chop: real fetch/detection; direct hook assign/extract/Link/remap; sidecar 128 slices/bank mapping/regions/tap/threshold; playback lights real state source.
- Sample Select: real browse/search/sort/filter; direct hook load pad/bank/kit/Match Key apply; sidecar pool/tags/recent/Home Folder; FLAC/MP3 route below.
- Mixer: direct hook volume/pan/mute/solo/inserts/sends/returns/output; meter route; automation parameter map; sidecar colour/Multi Select/mute groups/shape intent.
- Pad FX: stock buttons open screens; direct hook select/stack/latch/hide/plugin/print/sends/returns/automation; sidecar hide/stack/Fixed/print intent.
- Sample Record: stock buttons arm/play, button label Sample Record; direct hook/meter Input FX/To Seq/looper/skip-back/Flatten; sidecar target/threshold/looper metadata/keep-discard.
- Seq Record: stock buttons transport/metronome/count-in, button label Seq Record; direct hook overdub-new-track/empty pass/tracks-full/recorded mutes/automation edit; sidecar toggle/history/names/extra data; snapshot before stock save.
- File: real list/download/upload; new service commands rename/delete/move/copy/new folder/snapshot restore; path guard; delete behaviour below; sidecar reference updates.
- Feedback/Routing: route-cycle from settings; helper audio tap level/sample first, meter fallback; direct route-stop hook; sidecar thresholds/graph/event/unavailable reason.

## Warp and process

- Warp main engine: Rubber Band.
- Rubber Band R2 default on unit.
- Rubber Band R3 on PC or high-quality job choice.
- Signalsmith Stretch fallback for simple/modest warp and possible browser preview.
- SoundTouch not main route.
- Simple process jobs: Wingman DSP code, real WAV output, progress/cancel, no fake progress.
- Builder prompt states exact engine version, licence notices, quality labels, failure messages.

## Stems

- On-unit stem choice: user chooses Spleeter or HT-Demucs on unit.
- Both on-unit models included.
- Spleeter: faster, less clean.
- HT-Demucs: slower, cleaner.
- Licence notes recorded in prompt/notices, not a progress block.
- Spleeter code/models MIT statement from Deezer paper; exact source/version/hashes/notices recorded.
- HT-Demucs code MIT; weights research/scientific statement recorded.
- No silent fallback between engines.
- Progress, cancel, memory guard, real WAV outputs, destination pads/banks, failure reason stated.
- Companion stem choices: Spleeter, HT-Demucs, SCNet, Open-Unmix.
- Companion job: ONNX Runtime Web, WebGPU/WebAssembly route stated, model files/hashes/licence notices stated, upload-back route stated, memory/upload/load failure shown plainly.
- No cloud upload.

## Kit and expansion

- Kit layers: all layers kept, velocity/cycle/random/stack.
- Sidecar stores layer mapping, velocity ranges, cycle/random/stack mode, tune/pan/volume per layer.
- No silent layer drop; exact pad/layer/mode status reported if unit route cannot apply.
- Kit missing files: partial load, missing pads marked empty with report.
- Missing report lists pad, bank, layer, expected filename, searched folders.
- No silent old sample left on missing pad.
- Expansion .xpn: support unpack/list/load.
- Extracted expansion folders also supported.
- No bundling/uploading/sharing/committing user expansion WAVs, factory samples, cover art, demo sequences.
- Keygroup kits: build keygroup-to-pads mapping.
- Keygroup confirm shows source zones, root notes, target pads/banks, pitch change per pad, missing files, layers kept.
- Sidecar stores original keygroup zones.
- Demo .sxq: preview and load sequence choice.
- .sxq load confirm shows target sequence, BPM, bars if known, pads used, missing samples, overwrite warning; snapshot/undo before load.
- Expansion scan: card EXPANSIONS folder plus Kit Home plus current browse folder.
- Internal factory Kits read-only listing where path guard allows.
- Show source folder for duplicates; no silent duplicate hiding.
- Formats in scope: stock .xpj plus ProjectData, .xpm drum/keygroup, .xtd, .xpn, extracted expansion folders, .mpcsample listing/load, .sxq demo.

## FLAC and MP3

- Stock MPC Sample import includes FLAC and MP3.
- Stock Save Project writes decoded WAV into ProjectData through WaveFileWriter, forces .wav extension, does not copy/reference original FLAC/MP3.
- Sample Save defaults to .wav output.
- Wingman route: native stock load first.
- Companion/service decode for preview, waveform, chop detect, key detect, Match Key analysis.
- Decoder: dr_flac and dr_mp3 from dr_libs; exact version/commit and licence notice in builder prompt.
- Fallback transcode to WAV when native load fails or Wingman editing job needs own WAV working file.
- Original FLAC/MP3 untouched.
- Sidecar records original source path, transcoded WAV path if created, preview settings, Match Key settings, pool/tags/recent, load mapping.
- Report wording: native-loaded, transcoded-loaded, preview-only, failed, unavailable with exact reason.
- Partial bank/kit load lists succeeded and failed pads separately.

## File delete

- DFOS-style Trash, never permanent from File delete action.
- Confirm shows file/folder, count, size, Trash destination.
- Restore route brings item back.
- Loaded project folder and parents refuse delete.
- System, root autorun, internal system blocked.
- Sidecar references update after trash/restore.

## Existing approved scope reminders

- Sidebar: Follow Unit, Song, Tracks, Sample, Sequence, Mixer, Pad FX, Chop, Sample Select, Sample Record, Seq Record, File, Routing, Mirror, Phase 3, Settings.
- Browser is File. Tuner and Metronome in Settings.
- Save Project saves stock project plus Wingman sidecar data; no separate Save Wingman Project Data button.
- Snapshot automatically before stock save; warning/block only if snapshot fails.
- Disconnected Companion disabled totally except Connect button at top, shows Disconnected, auto-reconnect every 4 seconds, no mock state/mode.
- HTTPS only, HTTP 7411 removed completely.
- Remote Screen path: hold SHIFT + PAD 8, Dev Enhancements (Beta), turn on Remote Screen, unit shows Address and Password; Companion does not ask password entry.
- Internal File tab maps to /data allow-list discovery, never card folder named Internal.
- Test source colours: SampQOL purple, DFOS yellow, overlap teal, remove in later builds when Kramer says.
- Debug Black Box and minidump plus stack trace approved, no full core dump, keep last 5 crash dumps.
- Reboot B2 code removed; no asking/testing/gates related to it after removal.
- Decoy protection remains inactive/doubly gated unless Kramer changes decision.
- Touchscreen/handphone tests final pre-public only.
- Remote Screen Share Audio logged future, not built unless Kramer says.

## Sidecar save, startup restore, and autosave protection (21 Dec 2026)

### Decided

- Automatic sidecar save and startup restore of the last song.
- A new empty project saved and then rebooted stays empty.
- The hard-coded default song is not the visible startup song.
- An unsaved song is restored after reboot from an unsaved-song file.
- Unsaved song adoption happens on first save only, never on load.
- Loading a different project shows that project's sidecar song or an empty song, never the previous unsaved song.
- Save timing uses a short debounce after edits to avoid constant encoder writing.
- Selected step, playhead bar, loop, and loop brace restore after reboot.
- Playback never auto-starts after reboot.
- Selection-only changes also save with debounce.
- Fingerprint uses load-time project facts, fixed in the same build.
- Settings Log shows everything for debugging for now.
- Log includes every successful automatic save, failures, restore, binding, and empty-project events.
- Green success and red failure panels are removed from all pages.
- The green panel is never added anywhere again.
- Panel messages go to a scrollable Settings text area labelled "Log".
- A damaged sidecar stays untouched until the first new edit overwrites it.
- A missing remembered project stays remembered.
- Remembered project checking happens once at startup only.
- No constant checking, polling, or mid-session auto-switch on card insert.
- A current unsaved project stays current on card insert.
- On reboot, an existing unsaved current project wins over a found remembered project.
- Remembering a path does not overwrite the existing project file.
- Sidecar writes follow edits or selection debounce, project-switch flush, Save Project, overlay exit after edits, or transport stop after edits.
- Manual project load flushes pending edits first, then loads the chosen sidecar or an empty song.
- Saving a current unsaved project adopts the unsaved song on first save and updates the remembered path.

### Reference behaviour and difference

- Reference sidecar storage covers extra settings only, not song steps.
- Reference sidecar saving is immediate per edit, with no sidecar debounce.
- Reference unsaved state stays in memory only.
- Reference first save adopts state; load never adopts and clears to defaults.
- Reference new empty projects use defaults.
- Reference reboot has no sidecar restore until the project load hook fires.
- Reference autosave recovery is separate, with 3 seconds without input and a 60-second maximum.
- Stock projects do not store the Song chain, repeats, per-step tempo, cell mutes, loop brace, selected step, playhead, or undo.
- The sidecar therefore stores extra Song information.
- Debounced saving is an approved deviation to avoid constant encoder writing.

### Autosave recovery decisions 8 to 12 (21 Dec 2026)

- Decision 8: autosave recovery timing is configurable in Settings.
- Settings label: "Timing in between autosave".
- Timing in between autosave is the interval between recovery writes.
- Interval range is 60 seconds to 5 minutes, default 60 seconds.
- Settings label: "Idle time before autosave, for crash recovery".
- Idle time range is 1 to 60 seconds, default 3 seconds.
- Recovery writing waits for the configured idle time without input.
- Continuous editing does not delay recovery beyond the configured interval.
- Decision 9: recovery history keeps dated copies.
- Settings label: "Number of recovery copies to keep before overwrite".
- Recovery copies range is 10 to 100, default 20.
- Recovery copies live in the WingmanQOL folder.
- Recovery does not constantly overwrite the same file.
- Decision 10: autosave covers project recovery plus sidecar Song save.
- Project recovery protects stock sequences, tracks, notes, sample assignment, and project state.
- Sidecar Song save protects the Song chain and working place.
- Decision 11: startup prompts to choose recovery or the saved project.
- The prompt offers unsaved recovery and does not auto-load the remembered saved project over unsaved work.
- Unsaved current work keeps priority until a startup choice is made.
- Decision 12: cleanup keeps the newest configured number of recovery copies, default 20.
- Older recovery copies are deleted automatically.
- Each cleanup deletion writes a message in the Settings Log.
- Log deletion means a deletion message in the Log, not deletion of the Log.

### Autosave indicator and Settings (21 Dec 2026)

- Autosave shows a small dot indicator in Companion only.
- The dot sits at the far left, top corner of the Companion header.
- Dot diameter is 8 pixels.
- Idle state reserves the empty dot space, with no layout shift.
- No autosave dot appears on the device, in the Song overlay, on stock pages, or in Mirror.
- Amber dot means autosave is writing.
- Green dot means autosave succeeded and shows for 1 second.
- One dot aggregates project recovery and sidecar Song save.
- Red dot means an unresolved autosave failure remains.
- Red remains until the failed write type succeeds.
- Red survives service restart and reboot.
- Hover shows "Autosave", the project name, the sidecar name, and the writing, success, or failure state.
- Hover progress is state only, with no percentage.
- Autosave does not show a progress bar blocking use.
- Settings Log shows everything.
- Settings Log keeps the newest 500 text messages.
- Every Settings Log message includes date and time.
- Settings Log survives Companion reload, service restart, and reboot.
- Settings labels are exactly "Timing in between autosave", "Number of recovery copies to keep before overwrite", and "Idle time before autosave, for crash recovery".
- No small comments or explanations are added under those Settings labels.

### Song drag, device controls, and labels (21 Dec 2026)

- Companion Song step drag shows a full chip copy following the pointer.
- The original chip stays in place as a dimmed placeholder during drag.
- Drag can start from the whole chip or from the grip.
- Drag becomes active after the pointer moves 6 pixels; a press and release below that distance selects the step.
- Inside Song and Song Arrange, SHIFT encoder turn moves between tracks, up and down.
- Clockwise SHIFT encoder turn selects the next track down.
- Counter-clockwise SHIFT encoder turn selects the previous track up.
- SHIFT encoder turn no longer changes zoom.
- K3 remains BARS ACROSS, and the K3 ZOOM label while SHIFT is held is removed.
- Inside Song and Song Arrange, SHIFT+MINUS is undo and SHIFT+PLUS is redo.
- Undo and redo cover Wingman Song changes only, not stock project changes.
- No new SHIFT labels are added for undo, redo, or track navigation.
- The status-line label while SHIFT is held is exactly "Shift+Mute - MUTE TRACK".
- Inside Song and Song Arrange, plain PLUS moves the current selected step right by one place.
- Inside Song and Song Arrange, plain MINUS moves the current selected step left by one place.
- Plain PLUS and MINUS no longer select the previous or next track inside Song and Song Arrange.
- When the selected step is already the first step, plain MINUS does nothing.
- When the selected step is already the last step, plain PLUS does nothing.
- After a successful move, selection becomes the step that has just been moved, in its new place.

### Next build scope (21 Dec 2026)

- Superseded: the next build scope was Song persistence and sidecar autosave only for 0.3.56, which is built; the current build boundary is stated in the UI scope decisions section below.
- Song persistence and sidecar autosave means the decided sidecar save, startup restore, unsaved song, empty project, debounce, working-place restore, fingerprint, damaged sidecar, and remembered project behaviour recorded above.
- All other decided changes defer to later builds.
- Deferred does not mean optional.
- The order among deferred items is not decided in these documents.

### Song autosave decisions 1 to 8 (21 Dec 2026, next build)

- Decision 1: debounce is 2000 milliseconds after the last edit, with no maximum wait during continuous editing.
- Decision 1: immediate saving happens on project switch, on the Save Project command, on Song overlay exit after edits, on transport stop after edits, and on first save adoption.
- Decision 1: the exact debounce time settles the earlier short debounce decision.
- Decision 2: the save failure warning appears in Inspector with exact wording "Song save failed".
- Decision 2: no other text is added in Inspector without a user decision on the exact wording.
- Decision 2: green and red panel removal, Settings Log, and the autosave dot stay deferred to later builds, so those panels stay as they are today in this build.
- Decision 3: card projects and internal-memory projects are both remembered in this build.
- Decision 3: internal-memory project paths are not silently refused.
- Decision 4: power-loss safe writing sits in the shared write routine for all files using it.
- Decision 4: the earlier Song-files-only wording is superseded after rollback.
- Decision 4: the build report lists every caller of the shared write routine, so the wider effect is stated plainly.
- Decision 4: writes stay outside the model lock and outside playback, audio, and encoder paths.
- Decision 5: default Song steps are removed.
- Decision 5: hard-coded Sequence 1 to Sequence 4 are removed when no project is loaded.
- Decision 5: hard-coded sequences are invented by code at fresh start and are not sequences loaded from a project.
- Decision 5: sequences loaded from a real project stay untouched.
- Decision 6: track selection alone does not save.
- Decision 6: the selected track is not restored after reboot.
- Decision 7: the playhead restores to the start of the saved bar only.
- Decision 7: exact position inside the saved bar is not restored.
- Decision 8: project read opens and write opens are separated in this build.
- Decision 8: hardware testing proves save, save-as, and reboot behaviour before the build is called fixed.
- Decision 8: debug code is written in this build for later fixes.
- Decision 8: debug logging covers project read-open, project write-open, project close, project bind, sidecar write success, sidecar write failure, remembered project restore, unsaved song restore, first save adoption, load never adopting, empty project restore, damaged sidecar, fingerprint match, fingerprint mismatch, and missing remembered project.
- Decision 8: debug code does not change live behaviour and does not add screen text.

### Decompile findings for Song autosave (21 Dec 2026)

- Stock normal boot opens a small empty project.
- Startup restore therefore loads the remembered project and sidecar itself, without waiting for stock to reopen the project.
- A Load last project choice beside crash wording is a crash-recovery choice, not proof of normal boot reopening.
- The reference method separates save, load, and new through three different stock functions.
- Reference study is method only, with no reference code copied into WingmanQOL.
- Save and save-as reach the same reference-hooked stock save function, and the saved path comparison separates normal save from first save or save-as.
- The exact stock Save Project file route is still unknown: direct path writing against temporary file plus rename is not proven.
- Whether stock file writing differs between save and save-as underneath the stock save function is not proven.
- The helper hooks file open, fopen, and close routes today.
- The helper does not hook rename today.
- The project-open note throws away open flags and fopen mode today, so a save write-open and a load read-open look the same to the service.

### Song Arrange panel, timeline, and Inspector (21 Dec 2026, later builds)

- Bar and sub-bar markers start at bar 0 in the timeline area only.
- Markers are not drawn on the track name, M, S, slider, and percentage area on the left of each track row.
- The last bar marker must be visible at the final right edge of the timeline.
- Overlapped text on the loop brace is removed, with no replacement text.
- Loop is an on and off state alone, and the Play Once control is removed.
- Loop on gives a green loop brace, and Loop off gives a grey loop brace.
- Arrange track rows must contain cells matching the cells shown on the device and in Mirror.
- Arrange zoom uses a slider plus Control key and mouse wheel, centred on the playhead.
- Plain mouse wheel scrolls Arrange instead of zooming.
- Visible zoom range is 2 bars across to 64 bars across; the earlier 128 bars across value is superseded.
- Superseded: the zoom slider beside Loop wording is replaced by the decided Arrange header order Loop, play button, Zoom, with label exactly "Zoom".
- The Selected step drag handle and the code for dragging it are removed.
- Inspector Selected step is the editing place for step properties.
- The main Selected step panel is removed, so there is one editing place only.
- Superseded: the Inspector Sequence row only renames wording is replaced by the separate Inspector sequence chooser labelled exactly "Sequence" and the rename row labelled exactly "Name".
- Choosing which sequence the selected step plays stays on the chip or on the device.
- Repeats and Tempo are edited in Inspector.
- Step and Bars are display only in Inspector.
- Bars is not edited directly, because Bars is calculated from sequence bars multiplied by Repeats.
- No text is added in Inspector without a user decision on the exact wording.
- The Companion page and unit page sync line is removed from Inspector, with no replacement text.
- Selected step and Mirror positions in Inspector are swapped, with Selected step above Mirror.
- The Mirror replica itself is unchanged by the position swap.
- Timeline chips sit at the top of the timeline.
- The separate Song panel and the separate Song step chip section are removed.
- A timeline chip shows the sequence name only.
- Step text, drag handle, bars and repeats text, and BPM text are removed from the chip; those properties live in Inspector only.
- Timeline chip width is dynamic and resizes with zoom and other changes, matching the bars occupied by the step.
- The sequence name can be cut off when the timeline chip is too narrow.
- Clicking a timeline chip selects the step only and does not move the playhead.
- Dragging a timeline chip reorders Song steps.
- Earlier drag decisions still apply to the timeline chip drag: a full chip copy follows the pointer, the original chip stays as a dimmed placeholder, and drag becomes active after 6 pixels of pointer movement.
- The earlier grip drag start is superseded, because the timeline chip has no drag handle.
- Actual bar numbers appear in a separate row below the timeline chips, instead of bar range text on the chip.
- The bar number row changes dynamically depending on the number of bars visible on the Arranger.
- Zoom levels include whole bar numbers, then 1, 1.2, 1.3, 1.4, 2, then 1, 1.1.3, 1.2, 1.2.3, 1.3, 1.3.3, 1.4, 1.4.3.
- Clicking the bar number row moves the playhead to the clicked position.
- When Inspector is hidden, the Arranger expands to take up the available width.
- Show inspector and Hide inspector buttons are replaced by a small edge arrow tab at the right edge.
- The edge arrow tab stays the same height whether Inspector is shown or hidden, and must not change panel height.
- The sidebar label "Song" becomes "Song Arrange".
- The Arrange panel title "Arrange" becomes "Song Arrange".
- The Inspector Song page label becomes "Song Arrange".
- The play button moves to the Arrange panel header, next to the right of the Loop button.
- BPM is shown when entering the Song page, without editing first.
- Superseded: the Arrange header order decision is resolved as Loop, play button, Zoom left to right.
- Superseded: the chip sequence-choosing decision is resolved by the separate Inspector sequence chooser; chip click selects only and chip drag reorders.

### Initial Song steps and UI scope order (21 Dec 2026)

- Bug noted: loading a project can show an empty Arranger at STEP 0/0 and BAR 0 OF 0, even though sequences are in the song.
- Stock has Song mode, and stock Song steps are stored inside the project file.
- Analysis proved Wingman Song steps come from the Wingman sidecar only on project load.
- Stock Song steps read from the project file are thrown away during load binding.
- No sidecar Song therefore leaves Wingman Arranger empty, even when the stock project song contains sequences.
- STEP 0/0 means the service Song has zero Song steps, not only a Companion display fault.
- Fix scope choice B: build initial Wingman Song steps from the stock project song when no sidecar exists.
- Initial steps keep stock step order, sequence, repeats, and tempo.
- A readable Wingman sidecar wins over the stock project song.
- Sequence-only choice A: a project with sequences but no stock Song stays empty in Wingman Arranger.
- No Wingman Song step is invented for each loose sequence.
- Decision 1 choice A: initial steps on first load are marked dirty and autosave to a new sidecar after 2000 milliseconds.
- First load means loading a project with a stock Song and no Wingman sidecar beside it yet.
- Later loads use the sidecar Song once that sidecar exists.
- Decision 2 choice B: a damaged sidecar shows initial stock steps.
- The damaged sidecar file stays untouched until the first real Wingman edit.
- Initial steps shown for a damaged sidecar do not autosave before that first edit.
- Decision 3 choice A: a step pointing to a missing sequence is kept and marked missing.
- Total bars and overlay bars for a missing-sequence step must agree.
- Nothing is deleted silently for a missing sequence.
- Decision 4 choice A: only the first stock song is used when a project contains more than one stock song.
- First-stock-song-only behaviour is stated plainly in the build report.
- No song picker is added in this fix.
- Empty new project stays empty, with no hard-coded Sequence 1 to Sequence 4.
- Load still never adopts a previous unsaved Song.
- Debug logging records initial steps applied or not applied, with the reason.
- Reference comparison is method only, with no reference code copied.
- The reference sidecar stores extra settings only and does not store Song steps, so it never builds initial Song steps from a stock song.
- Reference sidecar saving is immediate per edit, load clears to defaults then reads the loaded sidecar or stays at defaults, and first save adopts in-memory extra settings.
- Order choice B: the initial Song steps fix is added to the UI changes build scope.
- No build starts from this order decision alone.
- Superseded: the Arrange header order decision is resolved as Loop, play button, Zoom left to right.
- Superseded: the chip sequence-choosing decision is resolved by the separate Inspector sequence chooser; chip click selects only and chip drag reorders.
- Superseded: the New Sequence place decision is resolved as no adding of a brand new sequence in Song Arrange.
- Narrow layout remains a later decision.

### Colour decisions and UI scope (21 Dec 2026)

- Arrange header order choice A: Loop, play button, and Zoom sit left to right in that order.
- The play button is immediately right of Loop, and the Zoom slider sits after the play button.
- This resolves the earlier header order decision needed line.
- Sequence choosing choice C: Inspector gets a separate sequence chooser.
- Timeline chip click still selects the step only, and timeline chip drag still reorders Song steps.
- Superseded: the Inspector Sequence row still only renames wording is replaced by the separate Inspector sequence chooser labelled exactly "Sequence" and the rename row labelled exactly "Name".
- Superseded: the Inspector sequence chooser wording is resolved as chooser label exactly "Sequence" and rename row label exactly "Name"; no Inspector text is added without a user decision.
- Device Song Arrange cells change from multi colour to gradient colour.
- Gradient brightness runs from brightest in Track 1 to dimmest in Track 16.
- Red is the default colour.
- Chip colour is per Song step, and track colour is per track.
- Companion timeline chips have a colour picker in Inspector under Selected step.
- Selected tracks also have a colour picker.
- Fixed colour palette only is used for chip and track, with no free colour picker.
- Palette range is the Ableton track colour picker range: 70 colours.
- Palette grid is arranged 7 columns by 10 rows.
- Exact Ableton colour values must come from a checked source table before build, with the source stated in the build report.
- Colour values are not guessed from memory.
- Chip picker label is exactly "Step colour".
- Track picker label is exactly "Track colour".
- Step colour and track colour save in the sidecar.
- Step and track colour changes autosave after 2000 milliseconds.
- Undo and redo include step and track colour changes.
- Companion Arrange cells match the device gradient exactly.
- Mute, selected, playing, missing, and playhead looks stay distinct from the gradient.
- Muted cells stay distinct from dimmest Track 16 gradient cells.
- Selected track, selected step, playing step, missing sequence, and playhead remain readable at every gradient brightness.
- Missing sequence distinction is not red alone, because red is the default colour.
- Superseded: the Inspector sequence chooser wording decision is resolved as chooser label exactly "Sequence" and rename row label exactly "Name".
- Superseded: the New Sequence place decision is resolved as no adding of a brand new sequence in Song Arrange.
- Narrow layout remains a later decision.
- No build starts from these colour decisions alone.

### Hybrid cell visual and remaining UI decisions (21 Dec 2026)

- Inspector sequence chooser label is exactly "Sequence".
- Inspector rename row label is exactly "Name".
- "Sequence" chooses which existing sequence the selected Song step plays.
- "Name" renames the chosen sequence.
- Repeats and Tempo stay as decided for Inspector Selected step.
- No adding of a brand new sequence in Song Arrange.
- No New Sequence entry is added to the Inspector Sequence chooser.
- No New Sequence button is added to the Arrange header.
- Creating a brand new sequence stays outside Song Arrange.
- Narrow layout decision is deferred.
- Narrow layout keeps current behaviour in the UI changes build, with layout design decided later.
- Deferred narrow layout does not mean optional.
- Hybrid Arrange cell visual decision from 19 Dec 2026 is added to the UI changes build scope.
- Non-empty Arrange cells are painted, and empty Arrange cells stay transparent.
- Real sample waveform peaks are extracted from sample files on the MPC Sample.
- Waveform peaks are cached by sample path plus size, modified time, or hash.
- Note-velocity bars are the distinct fallback for MIDI-only, uncached, missing, unreadable, or still-loading tracks.
- No fake waveform is painted.
- Hybrid waveform peaks and velocity fallback live together with gradient cells.
- Gradient colour is the cell colour, and waveform peaks or velocity bars are drawn inside the cell.
- Current state, checked read-only: waveform sample is not shown in Companion Arrange cells.
- Current state: MIDI velocity bars exist in code, but velocity scale is broken.
- Velocity is normalised to 0 to 1 when state is read, then bar drawing divides by 127 again, so loud and soft notes draw as the same tiny tick.
- Current state: velocity bar source is broken.
- Bars use one global track note list, not notes per sequence, so the same bars repeat in every Song step and repeat.
- Project loading does not fill track notes or track sample assignments, so a loaded stock project can show no Companion cells even though device shows coloured cells.
- Earlier builder limit, recorded plainly: real waveform peak extraction and cache were not delivered, because per-track sample paths, sizes, and modified times were not exposed.
- Velocity bars became the only cell visual, and no fake waveform was painted.
- Exact stock project fields for per-sequence track notes and sample assignments remain unproven until checked against a real project file.
- Field names are not guessed.
- No build starts from these decisions alone.

### UI scope decisions and cleanup (21 Dec 2026)

- Build boundary: this build is Song Arrange UI, the initial Song steps fix, colour, and hybrid cells only.
- Deferred from this build, not optional: project recovery copies, startup recovery prompt, Settings Log, autosave dot, Settings labels, and device controls.
- Deferred order remains a user decision, and no build starts from these decisions alone.
- Existing saved track colours are kept.
- Red gradient is the default only where no saved track colour exists.
- Step colour and Track colour palettes are collapsed under their exact labels.
- Clicking a palette label opens that 7 by 10 grid.
- Palette triangle indicator points right for closed and points down for open.
- Track colour sits in its own Inspector section.
- Track colour section heading is exactly "Track", with the selected track name shown.
- Gradient is linear, with Track 1 at full brightness and Track 16 at 55 percent brightness, in equal steps between.
- Muted cells keep a distinct look from dimmest Track 16 gradient cells.
- Waveform peaks show notes triggering the sample at their note positions inside the cell.
- Note-velocity bars remain the fallback when sample peaks are unavailable.
- Performance design: one canvas or one path per visible lane, not page elements per note or per peak.
- Performance design: only the visible window is drawn, with a small overscan.
- Performance design: static cells are separate from the moving playhead, so playback does not redraw waveform cells every animation frame.
- Performance design: one fixed-resolution envelope is precomputed per sequence and track.
- Performance design: peaks are extracted once per unique sample and cached by path plus size and modified time, or by hash where already available.
- Performance design: one background extraction worker streams the sample file, with no whole-file decode held in memory and no key detection.
- Performance design: project loading does not wait for peaks; velocity fallback shows until peaks are ready.
- Performance design: peak data stays outside repeated state, undo history, and sidecar autosave payloads.
- Performance design: the build report states peak values per sample, maximum cached samples, extraction queue limit, visible redraw limit, and maximum drawn segments per lane.
- Zoom is independent per screen.
- Companion Zoom range is 2 to 64 bars across.
- Device BARS ACROSS values are 4, 8, 16, and 32 bars across.
- Loop button wording is exactly "Loop".
- Loop button and loop brace are green when Loop is on and grey when Loop is off.
- The loop brace remains editable while Loop is off.
- The play button plays from the playhead.
- A stop square shows while playing; clicking stops and the play triangle returns.
- Bar number row click snaps the playhead to the nearest beat.
- Superseded decision lines earlier in this file are marked superseded where later decisions replaced them.
- No build, install, or merge starts from this documents update alone.

### Logged items and decisions after 0.3.61 install (22 Dec 2026)

- Mirror and device Song Arrange differ from Companion Arrange and still show 1 track only.
- Mirror inside Inspector is cut off on the right and rescaled badly.
- Step color and Cell colour palette opens inside the popup menu, not in a separate dialog.
- Sequence track volume sliders show 0% while sound plays; slider control changes to a knob.
- Knob size must not increase sequence track row height.
- Song Arrange panel flows to the bottom of the browser.
- Sequence track rows rescale taller to use available panel height, up to a maximum row height.
- Double click on a Song Arrange cell previews that cell only.
- Stop button sits next to Play.
- Double click Stop mirrors the MPC Sample double Stop press and stops all playback immediately.
- Factory demo sequence names can repeat inside the project file; Demo4 stores Sequence 01 for seven sequences and Sequence 05 for one sequence.
- Song step chips show stored sequence name plus actual sequence label in brackets, for example `Sequence 01 (Seq A01)`.
- Sequence track name space increases so sample names truncate less.
- New project with no sidecar creates Song Arrange steps from the stock Song.
- Initial Song steps use palette colours in sequence, left to right and row by row through the Step colour palette.
- Sequence tracks use gradient of the same colour, with track 1 brightest.
- Mousewheel over the Zoom slider changes zoom.
- Zoom level shows under the Zoom slider.
- Scrollbar choice A: style the browser scrollbar itself, thinner and darker with rounded ends and no arrow buttons, keeping native dragging, mousewheel, keyboard, and touch scrolling.
- Remove top status items `Page sync applied: false`, `Unit: sequence-mode + note-repeat`, and connected address text.
- Remove top header `Sequence` label and sequence dropdown.
- Fold button is green when folded and off or grey when not folded.
- Save Project diagnostics proof passed for read-only Demo4 and writable UserContent project.
- Read-only Demo4 diagnostics: folder writable false, read-only demo true, sidecar write false, stock save triggered false, Song save failed false, response ok false.
- Writable UserContent diagnostics: folder writable true, read-only demo false, sidecar write true, stock save triggered false, Song save failed false, response ok true, sidecar file created.
- Button label `Save Project (stock + sidecar)` is misleading while stock save is not triggered.
- Decision: build the real stock Save Project sequence, not rename the button to sidecar-only wording.
- Real stock Save sequence route: synthetic SHIFT, PAD 16 Project menu, encoder to Save Project, encoder press, B3 Do It, wait for helper stock project close-write, then flush sidecar.
- Stock saved is reported only after helper stock project close-write is observed; sending keys alone never reports stock saved.
- Empty Song Arrange with sequences present shows a blank working grid so steps can be added.
- Song Arrange never shows a blank bugged-looking or crashed-looking grid.
- No Song steps and no sequences shows text instead of grid: `Record sequences to start arranging`.
- Loop, Play, Zoom, and Fold controls are disabled when no Song steps and no sequences exist.
- No build, package, install, reboot, or merge starts from this documents update alone.

### Decisions, designs, and test records update (25 Dec 2026)

#### Mute and Solo decisions

- Solo wins over row mute and cell mute for soloed rows.
- Non-soloed rows are silent while any Solo is on.
- Multiple solos are allowed.
- Solo on turns that row Mute off.
- Arrange Mute silences the exact bank and pad row across the whole Song.
- Device SHIFT+MUTE toggles exact bank and pad mute, dims the row, silences the part, no yellow pad flash.
- Device plain MUTE mutes the exact bank and pad part in the selected Song step only.
- Pending: part-mute scope details, stop-restore behaviour, legacy cell-mute migration, SHIFT+MUTE wording.

#### Device Stop decision

- Option A decided: WingmanQOL detects the second STOP press inside device Arrange and runs stop-all immediately.
- Long ringing samples stop.
- Arrange stays open.

#### Warp decisions and pending decision

- Warp engines: Rubber Band R3 and Signalsmith Stretch, choice in Settings, both built first, ear test after route works.
- No copied Ableton code.
- Warp transient-to-BPM mapping is included in next-build item 12 scope: detected transients mapped onto target BPM grid positions, variable time stretch between transients.
- Pending variables: transient threshold and spacing, target grid, mapping rule and manual markers, segment stretch limits, preview markers, helper variable time map route.
- Pending Decision 3: Warp preview processed sample first, or replace original sample after confirmation.

#### Stock Save final decision

- Follow the SampQOL route.
- File page Save is sidecar only, labelled and reported as sidecar only.
- Stock .xpj is saved through the stock Project menu.
- WingmanQOL hooks stock save and load so the .wmqol sidecar saves and loads with the stock project.
- No synthetic Project-menu route.
- No internal save call.
- No helper probe for stock Save.
- Earlier synthetic stock Save wording in older sections is superseded by this decision.
- Never claim project saved when only the sidecar saved.

#### Approved designs

- Pad Sample design: waveform above pads, pads 4 by 4 at the bottom, bank buttons at the top of the pads, waveform inside each pad, label under pad, selected pad yellow glow, beige panel, blue gradient buttons, orange active, black and green buttons, uppercase labels, compact Chop, Process, Warp, and Pitch controls side by side.
- Pad Sample approved screenshot: docs/ui-screenshots/pad-sample-mockup.png.
- Song Arrange approved screenshot: docs/ui-screenshots/song-arrange-mockup.png.
- File page approved screenshot: docs/ui-screenshots/file-page-mockup.png.
- File page design: Back, Forward, Up, Inspector right, Internal and SD tabs red, orange selected. Servers tab is removed by next-build item 23.
- File page route: Chonky2 interface, Melodee pattern only, no copied AGPL code, drag-and-drop upload with confirm overwrite, Modified column, Internal shows MPC Documents and UserContent only, never hide autorun.sh, always hide system files.
- Song Arrange design: sequence track rows maximum height 56px, name column 220px, sample name first, row label default Kick A01 style, Inspector label exactly Track colour, Fold hides empty by default, press shows all 128, Companion selection changes nothing on the device.
- Empty Arrange with sequences shows a blank grid.
- No steps and no sequences shows exact text Record sequences to start arranging, with Loop, Play, Zoom, and Fold disabled.
- Colour palettes open inside the popup.
- Zoom wording is bars across, mousewheel on the slider.
- Double-click previews the exact cell through browser WebAudio.
- Fold button is green when folded.
- No top pills, no Sequence dropdown, no added panels.
- Inspector width 392px, Mirror exact 320 by 240.
- KNOB FX is not a Song Arrange exit button.
- Tracks is a Companion sidebar page, and next-build item 7 hides Tracks from the Companion sidebar.
- UI Designer is a separate app outside the repo and sidebar. Layout saving was removed.

#### Volume decision

- Volume knob controls instruments[padIdx].mixable.volume for the exact bank and pad.
- This field also changes live pad play and every sequence using that pad.
- No fake volume knob.
- Write-and-reload proof is next-build item 18.

#### SMB and AFP removal decision

- Next-build item 23 removes SMB and AFP completely.
- Remove all code and libraries supporting SMB and AFP.
- Remove packaged smbclient and afpcmd helpers.
- Remove File page Servers screen, server entry, discovery, browse, download, and copy-to-card routes.
- Remove settings and stored server entries.
- Remove build references, packaging references, and tests for those routes.
- Items 20 and 22 are superseded and must not be built.

#### Test records

- 0.3.62 host tests: 862 passed, 0 failed.
- 0.3.62 supervisor tests: 188 passed, 0 failed.
- 0.3.62 helper tests: 34 passed, 0 failed.
- 0.3.62 card install: hashes 262 ok, 0 bad, 2 preserved against the zip itself.
- 0.3.62 supervisor pins check on MPC Sample: PASS, 241 pins.
- Settings, supervisor configuration, TLS, logs, and backups preserved at install.
- Hardware testing after 0.3.62 install found faults behind next-build items 1 to 22.
- Proven: boot ask-once with autorun.sh untouched at card root, duplicate guard, animated logo, clean shutdown, disconnected overlay, Mirror Remote Screen auto-login, browser audio stereo 2 channel 44100 Hz about 10 ms, pads, true held SHIFT, PAD BANK hold-and-choose, Direct SHIFT CHOP and UNDO, popup following, Save Project diagnostics both cases.
- Unverified, do not claim fixed: Companion Song follow after SHIFT+PAD12, Song restore and save detection from the 0.3.56 list, SHIFT labels, Mirror persistence and performance, File folder Rename, Copy, and Move, Warp on hardware, volume write-and-reload, playhead offset.
- Reboot B2 code is removed and verified absent. No asking, testing, or gates about it.
- Touchscreen and handphone tests are final pre-public only.
