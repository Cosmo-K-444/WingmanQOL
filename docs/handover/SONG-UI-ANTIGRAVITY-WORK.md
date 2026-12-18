# Song UI work for Antigravity

Date: 18 Dec 2026

## Read this first

- This is a work pack only.
- Muse must not make any Wingman build going forward.
- Kramer exact words: "i don't want you to make any build for wingmag going forward" [sic].
- Antigravity builds only when Kramer separately instructs Antigravity to build.
- This pack does not authorise a build, commit, merge, push, or install.
- Antigravity must not decide scope, order, optional items, or unknown routes.
- Everything in the approved list is included.
- Approve means the change exactly as shown, including removals.
- No gates, proving steps, optional labels, deferred labels, or phases added by Antigravity.
- Walk decisions items 1 to 7 are recorded in `SONG-UI-UNKNOWN-BLOCKS.md`.
- Item 8 onward is still open in `SONG-UI-UNKNOWN-BLOCKS.md`.
- Left click Arrange cell meaning in item 2 is still open.
- For a listed decision-needed item, stop and ask Kramer.
- Do not guess a decision-needed item.
- Verification steps are in `SONG-UI-VERIFICATION.md`.
- Mockup files are in `song-ui-mockup/`.
- Standing instruction, Kramer 18 Dec 2026: "do not add all these text and comments on your own".
- Do not add explanatory text, comments, notes, or labels to mockup, UI, docs, or code on your own.
- Only add text Kramer asked for or approved. If wording is needed, ask Kramer first.
- Kramer 18 Dec 2026: move the three mockup hint texts to mouseover tooltips on the titles.
- Kramer 18 Dec 2026: remove "Hold" and "Hold off". Leave the drag handle alone, not as a button.

## Repo state warning

- This pack was written in the local clone on branch `antigravity-20261218`.
- Local head at writing time: `e880870eb5d3726ec1a1b9b0eeb972ded5c98e15`.
- GitHub history was identity-rewritten on 18 Dec 2026.
- GitHub branch head after rewrite: `173d390a0a0c8ef319450123834ac451353d9ca3`.
- The local clone holds old diverged history.
- Do not push from the old local clone as-is.
- Refresh or re-clone to the rewritten GitHub history before Antigravity starts.
- Confirm branch, head, and clean tree in the first Antigravity report.
- No commit without Kramer go ahead for that commit.
- No merge into main until Kramer says exact words: `merge into main`.
- Git identity must be exact: `CosmoK <15144977+Cosmo-K-444@users.noreply.github.com>`.
- Never invent a no-reply email from a name.
- Verify first commit author and GitHub contributors after first push.

## Approved rows

Approved Stitch Director rows:

- 2 Header Play and Stop
- 4 Header Sequence picker
- 5 Header and sidebar logo
- 7 Song panel title and summary
- 8 Song honesty label
- 10 Song step buttons
- 11 Selected step editor labels
- 12 Selected step editor missing controls
- 13 Convert song to sequence
- 14 Arrange track lanes
- 17 New and rename sequence
- 18 Second Song chain list
- 19 Track mutes
- 20 Inspector Selected step card
- 23 Page footer
- 25 Extra colours in DESIGN.md
- 26 Type sizes and movement in DESIGN.md
- 27 Component Kit section in DESIGN.md
- 29 Narrow screens
- 36 Song play button label

Not approved rows, no change from these rows:

- 1, 3, 6, 21, 22, 24, 28, 30, 32, 33, 34, 35

Row 6 is not approved, but Kramer comment still applies:

- Row 6 comment: remove this note altogether.

## Kramer comments, exact

- Row 6: remove this note altogether
- Row 8: remove model as well
- Row 10: replace add, delete, duplicate clear all with a right mouse click menu. Drag and drop to arrange sequences. keyboard shortcuts to undo and redo
- Row 12: use drag and drop from the top (Hold off as drag handle, change button to drag source)
- Row 14: retain loop brace and playhead. silencing a track shows that track dimmed
- Row 17: sequence rename and new are in Seq section
- Row 19: remove R button. add slider for volume for each track. M for mute, S for solo.
- Row 20: instead of "Open step Sequence" Change to "Load Step Sequence". Clicking it will load the sequence into the grid
- Row 25: retain the old danger red
- Row 29: stitch will make a narrow view version later.

## Mockup

- Mockup page: `song-ui-mockup/Song Panel Mockup.html`
- Mockup screenshot: `song-ui-mockup/Song Panel Mockup.png`
- HTML SHA-256: `ce256b808869322e4c3c5f791b3371c4beaafb5d609eb038a156cb2c7cefb4c3`
- PNG SHA-256: `a39856244aa353def92a788819a065a49aec2cdc387b9c534f5a00e73aa17ead`
- Mockup is design reference only.
- Mockup example data must not be hard-coded.
- Mockup maths example:
  - Intro: 2 bars × 2 repeats = 4 bars.
  - Main Beat: 4 bars × 4 repeats = 16 bars.
  - Bridge: 2 bars × 2 repeats = 4 bars.
  - Outro: 2 bars × 1 repeat = 2 bars.
  - Total: 4 steps, 26 bars.
- Ruler, step cards, and Arrange blocks must use the same maths from real data.

## Current code map

Read these files before changing anything:

- `companion/src/App.tsx`
  - Header transport, sidebar, page routing, footer.
  - Song page currently renders `SongPanel` plus `SequencesSongPanel`.
- `companion/src/components/Pages.tsx`
  - `SongPanel`, song steps, selected step editor, Arrange lanes.
- `companion/src/components/Phase3Panels.tsx`
  - `SequencesSongPanel`, second Song chain list, New sequence, Rename, mute grid.
- `companion/src/components/Panels.tsx`
  - `InspectorPanel`, Mirror section, track volume, mute, solo.
- `companion/src/components/Phase2Panels.tsx`
  - Track rows with volume, M, S.
  - Sequence page panels. Check exact Seq section location here.
- `companion/src/store.ts`
  - Song step actions, sequence select, track volume, mute, solo, history restore.
- `companion/src/types.ts`
  - `SongStep`: id, sequence, repeats, hold, tempoBpm, mode.
  - `SequenceInfo`: id, name, bars, mutes, solos.
- `companion/src/styles.css`
  - Sidebar, Inspector, Song steps, Arrange lanes, narrow-screen rules, footer.
- `mod/src/wingman0336.cpp`
  - `set_song_arrange` and `flatten_song_to_sequence` command handling.
  - Song Arrange data is model and `.wmqol` sidecar.
- `mod/src/state.cpp`
  - Sidecar read and write.

## Exact work

### Header and sidebar

- Row 2: header Play button shows play icon plus word `Play`.
- Row 2: header Stop button shows stop icon plus word `Stop`.
- Keep existing Play and Stop actions.
- Keep Stop double-press stop-all behaviour unless Kramer changes it.
- Row 4: header Sequence picker shows number first.
- Exact format: `2. Main Beat (4 bars)`.
- Use real sequence id, real name, real bars.
- Row 5: header shows small logo icon plus `WingmanQOL` words.
- Row 5: sidebar brand shrinks to small `WingmanQOL` pill at top.
- Keep sidebar page order exact:
  - Follow unit, Song, Tracks, Sample, Sequence, Mixer, Pad FX, Chop.
  - Sample Select, Sample Record, Seq Record, File, Routing, Mirror, Phase 3, Settings.
- Row 6 comment: remove sidebar Follow note altogether.
- Do not add UI Designer to sidebar.
- Designer is a separate app, not in repo or companion sidebar.
- Layout reading and saving stays removed from WingmanQOL.
- Row 23: remove page footer.
- Keep real version and firmware wording from current code.
- Do not use Stitch `v0.9-alpha`.
- Do not use Stitch firmware `1.4.2`.
- Real firmware in current work: `1.4.0.8`.
- Do not add Reconnect button.

### Song panel top

- Row 7: panel title is exactly `Song`.
- Row 7: summary format is `{step count} steps · {total bars} bars total`.
- Remove `Song — DFOS Arrange` title.
- Remove song range, lane count, and `SHIFT+PAD12` note from Song panel summary.
- Row 8: remove long honesty status sentence from Song panel.
- Row 8 comment: remove `model` badge as well.
- Row 36: small play icon at top right of Song panel.
- Row 36: no words on that Song panel play icon.
- Song panel play icon uses existing `playSong` action.
- Header Play and Stop words remain.
- Empty song: Song play icon disabled, same empty-song meaning as current Play song.
- Do not show fake example names, tempos, or bars as real data.
- No visible hint text under the song steps.
- Mouseover tooltip on `Song` title, exact existing words: `Drag a step to arrange the song. Right-click a step for Add, Delete, Duplicate, and Clear All. Keyboard: Ctrl + Z undo, Ctrl + Shift + Z or Ctrl + Y redo.`

### Song steps

- Steps stay across the top of Song panel.
- Each step shows step number, sequence name, repeats.
- Selected step must match editor and Inspector everywhere.
- Row 10: remove visible Add, Delete, Duplicate, Move Left, Move Right, Clear All, Song-panel Stop, Undo, Redo buttons.
- Row 10 comment: Add, Delete, Duplicate, Clear All go in right mouse click menu.
- Touch long-press opens same menu, item 6 decided Choice A.
- No visible step buttons return.
- Right-click menu opens from Song panel and from a song step.
- Right-click on a step selects that step first.
- Menu items exact: `Add`, `Delete`, `Duplicate`, `Clear All`.
- Add adds current header sequence as a new step after selected step.
- If no step exists, Add adds current header sequence as first step.
- Delete deletes selected step.
- Duplicate duplicates selected step sequence, repeats, tempo, and playback mode.
- Duplicate inserts copy after selected step.
- Clear All asks plain confirm first, then clears all steps.
- Row 10 comment: drag and drop arranges sequences.
- Drag a step onto another step inserts it at that target step position.
- Steps after target shift right.
- Drag starts after 6px movement.
- Dragging must update step order, ruler, Arrange blocks, editor selection, and Inspector.
- Row 10 comment: keyboard shortcuts undo and redo.
- `Ctrl+Z` undo.
- `Ctrl+Shift+Z` redo.
- `Ctrl+Y` redo.
- Undo and redo scope is item 8, still open. Do not decide it.
- Undo and redo must not run while typing in input, select, or textarea.
- Every Add, Delete, Duplicate, Clear All, drag reorder, and selected-step edit is one undo step.
- History restore must keep selected step valid.
- If selected step was deleted, select nearest remaining step.
- If song becomes empty, editor and Inspector show plain empty state.

### Selected step editor

- Row 11 labels exact:
  - `Sequence`
  - `Repeats`
  - `Tempo (BPM)`
  - `Playback`
- Playback choices exact: `Loop`, `Once`.
- Sequence picker shows number first, for example `2. Main Beat`.
- Repeats range stays current code range 1 to 64 unless Kramer changes it.
- Tempo value 0 means follow transport BPM.
- Row 12: remove Section picker from Song panel.
- Row 12: remove `Set section` button from Song panel.
- Row 12: remove `Open step sequence` from Song panel.
- Row 12 comment exact, superseded by Kramer 18 Dec 2026 removal below: use drag and drop from the top (Hold off as drag handle, change button to drag source).
- Remove `Hold` and `Hold off` completely from Song panel, selected step editor, step cards, and Inspector card.
- No Hold label, control, state display, or click toggle in Song UI.
- Leave drag handle alone in selected step editor: drag dots only, no label.
- Drag handle is not a button. Do not use a button element for it.
- Drag handle is drag source for selected step only.
- Drag drag handle onto a top song step moves selected step to that position.
- Clicking drag handle does nothing.
- No visible editor note text under selected step editor.
- Mouseover tooltip on `Selected step` editor title, existing words with real step values: `Step {n} of {count}: {sequence bars} bars × {repeats} repeats = {step bars} bars, starting at bar {start bar}. New sequence and Rename are in the Seq section on the Sequence page.`
- Drag handle inserts at target step, item 5 decided Choice A.
- Drag starts after 6px movement.

### Removals on Song page

- Row 13: remove Convert song to sequence name box.
- Row 13: remove `Export to Sequence` button.
- Row 17: remove `New sequence` from Song page.
- Row 17: remove Rename current box and button from Song page.
- Row 17 comment: sequence rename and new are in Seq section.
- Put `New sequence` and Rename current in Seq section on Sequence page.
- Reuse existing `createSequence` and `renameSequence` store actions.
- Row 18: remove second Song chain list panel from Song page.
- Song page must not render `SequencesSongPanel`.
- Removing second list also removes its Play song and Clear song buttons.
- Row 19: remove `Clear all mutes` from Song page.
- Row 19: remove recall note from Song page.
- Row 19 comment: no R button anywhere in Song track rows.
- Do not add PLUG, S TAKE, DRUM type labels, or Add track.
- Do not add per-track sequence choice.
- One sequence per song step stays the model.

### Arrange lanes

- Row 14: Arrange panel with 16 track rows.
- No visible hint text beside `Arrange` title.
- Mouseover tooltip on `Arrange` title, exact existing words: `All 16 tracks, every step and repeat. M is mute, S is solo, slider is volume.`
- All 16 tracks show, even empty tracks.
- Remove lane count buttons 4, 8, 16 from Song panel.
- Ruler shows every song step.
- Ruler shows step number, sequence name, repeats, and bar span.
- Blocks cover every song step and repeat.
- Blocks must match total bars maths.
- Row 14 comment: retain loop brace.
- Loop brace shows steps with Playback Loop.
- Row 14 comment: retain playhead.
- Playhead shows current song position from existing song state.
- If exact bar position is unknown, show current step position plainly.
- Do not fake a moving playhead from no data.
- M silences whole track, whole track row dimmed, item 1 decided.
- Dimmed row must still show M, S, volume slider, track number, and track name.
- Right-click Arrange cell, choose mute, silences that cell only, cell dimmed, item 2 decided.
- Touch long-press Arrange cell opens same mute menu, item 6 decided Choice A.
- Whole-track silence and cell silence are separate.
- Left click Arrange cell meaning is still open. Do not invent it.
- Row 19 comment: M for mute.
- Row 19 comment: S for solo.
- Row 19 comment: volume slider for each track.
- Volume slider range 0 to 100 percent.
- Volume slider changes sequence track volume, item 3 decided Choice A.
- Every song step using that sequence hears same track volume.
- Existing track volume route is used.
- No per-step volume.
- Solo uses existing solo route.

### Inspector

- Row 20: Inspector on Song page adds `Selected step` card.
- Card shows step number, sequence number and name, repeats, bars, Tempo (BPM), Playback.
- Card always matches selected step in Song panel.
- Row 20 comment: button words exact `Load Step Sequence`.
- Do not use `Open step Sequence`.
- Clicking `Load Step Sequence` loads sequence into companion grid by adding sequence at playhead in Song Arrange.
- Clicking it also changes MPC Sample screen through fake SHIFT+SEQ route, item 4 decided Choice B.
- Route: existing `select_sequence` command, companion Sequence grid page, helper fake SHIFT+SEQ press.
- Plain failure words if fake press route fails.
- No invented direct hook.
- Added sequence length is max number of bars in sequence.
- If playhead is inside a cell, whole cell shifts right by added sequence bars.
- Later cells shift right by same bars. Song grows. No split. No replace.
- Keep Mirror section in Inspector.
- Keep real Mirror controls.
- Do not replace Mirror with empty Stitch box.
- Do not add Reconnect button.

### Colours, type, movement

- Row 25: add extra colour names from Stitch design record.
- Exact colour values:
  - primary `#173A55`
  - on-primary `#BFE0F7`
  - ok `#3FB96F`
  - ok-text `#8FE0AE`
  - ok-bg `#17301F`
  - ok-banner-text `#B9ECC9`
  - error-bg `#381B1B`
  - error-text `#F3B3B3`
  - toggle-bg `#3D1417`
  - toggle-text `#F0B7BA`
  - play-bg `#2C4A34`
- Row 25 comment: retain old danger red.
- Danger red stays `#C62F36`.
- Do not use lighter danger `#D1595E`.
- Row 26: add display type size 26px.
- Row 26: add micro type size 12px.
- Row 26: state change movement 120ms.
- Row 26: pad press movement 60ms.
- Keep system fonts.
- Do not load Tailwind, Google Fonts, or Material Symbols from internet.
- Companion must keep working offline.

### Component Kit

- Row 27 approved.
- Five component kit files exist inside Stitch design system as embedded HTML variants.
- Files are badge, banner, button, card, typography.
- They are not present as `components/` folder in WingmanQOL repo.
- Add Component Kit section and files in design record exactly as approved.
- See unknown list for file location and content source decision.
- Do not invent component kit content without Kramer decision.
- Do not call Stitch without Kramer literal Go ahead for that exact Stitch task.

### Narrow screens

- Row 29 approved.
- Desktop layout keeps fixed 168px sidebar.
- Desktop layout keeps fixed 356px Inspector.
- Row 29 comment: stitch will make a narrow view version later.
- See unknown list for narrow behaviour decision.
- Do not invent a narrow layout.
- Do not label narrow work optional or deferred.
- Kramer decides narrow behaviour until Stitch narrow version exists.

## Stock and DFOS facts

- Tracks live inside sequences.
- Song has no separate tracks of its own.
- Song step points to one sequence with repeats.
- Track 1 in Sequence 1 and Track 1 in Sequence 2 are different recordings.
- Same sequence reused in Song replays same tracks in that sequence.
- Stock Song Mode: SHIFT+PAD 12.
- Stock pads select sequence.
- Stock B3 inserts sequence into song.
- Stock B2 removes highlighted sequence.
- Stock B1 exports audio mixdown or new sequence.
- Stock Save Project saves stock sequences, tracks, pads, and stock song list.
- Stock Save Project does not save WingmanQOL-only per-step tempo.
- Stock Save Project does not save WingmanQOL-only playback mode.
- Stock Save Project does not save WingmanQOL-only track silencing.
- WingmanQOL-only Song data needs `.wmqol` sidecar.
- Removing microSD and booting stock loses WingmanQOL-only Song changes.
- DFOS Song step has sequence, repeats, tempo, section name.
- DFOS Arrange has 16 track lanes, loop brace, playhead, track silence per step.
- DFOS Clip Matrix is not approved in this work.
- Row 34 per-track sequence blocks is not approved.
- DFOS is public reference only.
- Do not decompile DFOS.
- Do not copy DFOS code.

## Song saving and undo history

- Song steps save in WingmanQOL sidecar file beside project, item 7 decided Choice B.
- Undo history also saves in sidecar file.
- On loading, check project fingerprint against sidecar fingerprint.
- Fingerprint means short check code made from project facts WingmanQOL can read.
- Match: song steps load and old undo works.
- Mismatch: song steps show if sequences still exist, old undo turned off, plain warning shown.
- Missing sequence step marked missing, not deleted silently.
- Damaged sidecar or missing fingerprint: undo turned off, plain warning shown.
- Report exact project facts fingerprint uses.
- No silent claim every note was checked unless WingmanQOL read every note.
- Undo and redo scope is item 8, still open.

## Real, model, sidecar status to report

Antigravity report must state status per control plainly:

- Real route reused: header Play, header Stop, sequence select, track volume, mute, solo.
- Model or sidecar: Song steps, repeats, tempo, playback, drag arrange.
- Model or sidecar: right-click Add, Delete, Duplicate, Clear All, undo, redo.
- Model or sidecar: Arrange silencing and per-sequence mute recall.
- Removing honesty sentence and model badge changes wording only.
- Wording removal does not make Song changes stock playback.
- No placeholder added.
- Live MPC Sample behaviour stays unproven until Kramer tests on hardware.

## Packaging rules if Antigravity later builds

- Never copy CRLF into staging or package.
- Normalize text files to LF before packaging.
- Generate `mod-pins.conf` only after LF normalization.
- Pin format: hash, two spaces, relative path, no asterisk.
- Zip entries use forward slash paths only.
- Scan staging and zip for CR bytes before reporting ready.
- Scan zip entries for backslash before reporting ready.
- Never rename, hide, or move `autorun.sh`.

## Report format for Antigravity

Report in plain words:

1. Branch, head, clean or dirty tree.
2. Files changed.
3. Approved rows done, by number.
4. Removals done, by exact control name.
5. Unknown or block items hit, by number from unknown list.
6. Verification steps run, pass or fail each.
7. Real, model, sidecar, placeholder status per control.
8. Exact test steps for Kramer.
9. Commit, merge, push, install status.
10. Next action and Kramer exact cue.
