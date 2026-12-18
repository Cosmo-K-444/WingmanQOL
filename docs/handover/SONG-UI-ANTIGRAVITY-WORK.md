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
- Walk decisions items 1 to 24 are recorded in `SONG-UI-UNKNOWN-BLOCKS.md`. Item 20 is decided by GitHub-default desync fix.
- Item 4 is closed: hide Load Step Sequence button, do not ask again.
- Left click Arrange cell, Duplicate position, Stop place, and playhead bar snap are decided.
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

- Review branch: `antigravity-20261218`.
- GitHub review branch head before Song decisions document update: `3ff01fbc70f1ac2544b67820a14b709d9eb46c91`.
- Main: `c4965925a66fd71f8864ad114bb5480c550fa7a8`.
- GitHub is single truth. Do not touch local repo unless Kramer says so. Default is GitHub.
- Antigravity must fetch latest GitHub review branch before starting, verify head and Song UI documents, set exact identity before first commit, and not push old PC history.
- Confirm branch and head in the first Antigravity report.
- No commit without Kramer go ahead for that commit.
- No merge into main until Kramer says exact words: `merge into main`.
- Git identity must be exact: `CosmoK <15144977+Cosmo-K-444@users.noreply.github.com>`.
- Never invent a no-reply email from a name.
- Verify first commit author and GitHub contributors after first push.

## Approved rows

Approved Stitch Director rows:

- 2 Header Play and Stop, superseded by item 21: remove Play and Stop controls in header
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


## Approved row table

| Row | Exact change | Consequence | Unknown link | Verification |
|---:|---|---|---|---:|
| 2 | Header Play and Stop, superseded by item 21 removal | Header Play and Stop controls removed | Item 21 | 6, 52 |
| 4 | Sequence picker number first | Real id, name, bars shown | None | 6 |
| 5 | Header small logo plus WingmanQOL, sidebar small pill | Brand in header and sidebar | None | 6, 7 |
| 7 | Song title and steps/bars summary | DFOS Arrange title and SHIFT+PAD12 note removed | None | 10 |
| 8 | Remove honesty sentence and model badge | Wording only, status still reported in build report | None | 10 |
| 10 | Step buttons removed, right-click/long-press menu, drag, undo keys | Visible step buttons gone exactly as approved | Items 8, 22, 23, 24 decided | 11, 13, 52-54 |
| 11 | Editor labels Sequence, Repeats, Tempo (BPM); Playback label superseded by item 10 removal | Clearer labels; per-step Playback removed | Item 10 | 24, 28 |
| 12 | Section and Open step sequence removed from Song panel, drag handle alone, no Hold | Section control gone from Song panel exactly as approved | Item 13 old section data | 11, 20, 21 |
| 13 | Convert song to sequence and Export to Sequence removed from Song panel | Song panel cannot export to sequence | Item 14 command survival | 11 |
| 14 | Arrange 16 lanes, loop brace, playhead, dimmed silence | All tracks shown | Items 1, 9, 10, 11 | 29-35, 48 |
| 17 | New and Rename removed from Song page, Seq section on Sequence page | Controls move page | Item 15 exact place | 11, 38 |
| 18 | Second Song chain list removed | Its per-step editing, Play song, Clear song gone exactly as approved | None | 11 |
| 19 | M, S, volume slider each track, R removed, Clear all mutes and recall note removed | Track controls on Arrange rows | Items 1, 2, 9 | 29, 32-35 |
| 20 | Inspector Selected step card, Load Step Sequence button hidden item 4 | Card must match selected step, button absent | Item 4 closed | 36, 37, 55-58 |
| 23 | Page footer removed | Version and connection note at page bottom gone exactly as approved | None | 8 |
| 25 | Extra colours added, danger red stays #C62F36 | Named colours in design record/styles | Item 19 application place | 39 |
| 26 | Display 26px, micro 12px, 120ms, 60ms | Type and movement values defined | Item 19 application place | 40 |
| 27 | Component Kit section and five files in design record | Files exist in Stitch, not repo yet | Items 16, 17 | 41 |
| 29 | Desktop fixed sidebar and Inspector, narrow version later by Stitch | Narrow behaviour not invented | Item 18 | 42 |
| 36 | Small Song play icon, no words | Plays whole song from playhead, becomes Stop while playing | Item 21 decided | 10, 52 |

- Row 26 note: Kramer pasted tick list labelled row 26 as extra colours again. Stitch Director row 26 is type sizes and movement. Row number controls over pasted label.


## Not approved row table, no change

| Row | Title | Stitch change | Kramer decision | Current behaviour to keep |
|---:|---|---|---|---|
| 1 | Header version | v0.9-alpha | No change | Real version from current code, 0.3.36 in current work |
| 3 | Header connection words | Connected, Firmware 1.4.2, MPC Sample ready | No change | Current connection, page-sync, mode, status words; real firmware 1.4.0.8 |
| 6 | Sidebar Follow note | Shorter Follow note | No change to Stitch wording, comment remove note altogether | Follow note removed completely |
| 21 | Selected step mismatch | Editor and Inspector disagree | No change | One selected step everywhere |
| 22 | Inspector Mirror | Empty box plus Reconnect | No change | Real Mirror controls, no Reconnect |
| 24 | Fonts in DESIGN.md | Inter and Source Code Pro from Google Fonts | No change | System fonts, offline |
| 28 | How Stitch code is built | Tailwind, Google Fonts, Material Symbols from internet | No change | Companion built-in styles, offline |
| 30 | Example data | Invented names, tempos, bars | No change | Real project data only, mockup data not hard-coded |
| 32 | Arrangement blocks do not match song | Only Main Beat bars 1-4 | No change | Blocks cover every step and repeat |
| 33 | Invented track types and Add track | DRUM, PLUG, S TAKE, R, Add track | No change | No track types, no R, no Add track on Song page |
| 34 | Per-track sequence blocks | Each track chooses own sequence | No change | One sequence per song step |
| 35 | Arrangement ruler and song position | Ruler bars 1-8 only | No change | Ruler every step, repeats, bar span, loop brace, playhead |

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
- Row 20: instead of "Open step Sequence" Change to "Load Step Sequence". Clicking it will load the sequence into the grid. Superseded 18 Dec 2026, item 3: hide Load Step Sequence button, item 4, do not ask again.
- Row 25: retain the old danger red
- Row 29: stitch will make a narrow view version later.

## Mockup

- Mockup page: `song-ui-mockup/Song Panel Mockup.html`
- Mockup screenshot: `song-ui-mockup/Song Panel Mockup.png`
- HTML SHA-256: `ffadfe9ef0ecb6b30527f957a9f69176ee7ffacf204a46ec16cc00505e5fce52`
- PNG SHA-256: `58aae6f836000a33eb36dcfd8107e6c4ab820d0bb68e7836afc2f9a079263bbf`
- Mockup is design reference only.
- Repo mockup HTML hash above is source of truth for mockup copy.
- Hosted Song Panel Mockup, exported mockup files, and repo mockup files were refreshed 18 Dec 2026 on Kramer go ahead: header Play and Stop removed, Inspector Load Step Sequence button removed, hosted extra Selected step tooltip wording removed.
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

- Item 21: remove Play and Stop controls in header. Approved row 2 superseded.
- Kramer exact words: "Choice a, and remive the play stop controls in the header" [sic].
- Song play icon is Song transport: play triangle stopped, stop square while playing.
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
- Item 21 Choice A: Song play icon plays whole song from placed playhead.
- Whole-song Loop or Play Once and loop brace repeat apply.
- Stop place Choice A: Song play icon becomes Stop while playing. Click stop square stops playback, icon returns to play triangle.
- Header Play and Stop controls removed.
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
- Item 22 Choice B: Add step at playhead. Inside a cell, whole cell and later cells shift right, song grows, no split, no replace. Empty song Add makes first step. Selected step does not decide Add position.
- Delete removes one selected step only. Later steps shift left. Sequence stays. Undo brings step back.
- Item 23 Choice A: Duplicate copies all step fields with new step identity: sequence, repeats, per-step tempo or sequence-tempo choice, cell silences. Whole-track M, S, and volume stay with sequence.
- Duplicate position Choice A: copy goes after original step, later steps shift right.
- Item 24 Choice A: Clear All confirm exact wording `Clear the whole song chain?`. Confirm clears whole song arrangement only; sequences, tracks, notes, and samples stay. Cancel keeps song. Undo brings song back.
- Row 10 comment: drag and drop arranges sequences.
- Drag a step onto another step inserts it at that target step position.
- Steps after target shift right.
- Drag starts after 6px movement.
- Dragging must update step order, ruler, Arrange blocks, editor selection, and Inspector.
- Drag existing step carries sequence, repeats, tempo choice, cell silences, and step identity. Position only changes. Whole-track M, S, and volume stay with sequence. Loop brace stays song range; dragging a step does not move brace.
- Row 10 comment: keyboard shortcuts undo and redo.
- `Ctrl+Z` undo.
- `Ctrl+Shift+Z` redo.
- `Ctrl+Y` redo.
- Undo and redo scope is item 8 Choice C: every companion change.
- Undo and redo must not run while typing in input, select, or textarea.
- Undo covers Song steps, editor, M, S, volume, cell mute, Tracks, Mixer, Pad FX, Sample, Sequence, and other companion pages.
- Every route saves old value and new value honestly.
- History restore must keep selected step valid.
- If selected step was deleted, select nearest remaining step.
- If song becomes empty, editor and Inspector show plain empty state.

### Selected step editor

- Row 11 labels exact:
  - `Sequence`
  - `Repeats`
  - `Tempo (BPM)`
- Whole song Loop or Play Once with brace start/length, item 10. Remove per-step Playback Loop/Once meaning from selected step editor.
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
- New and Rename belong in Seq section on Sequence page, Kramer comment row 17.
- Exact Seq section panel and heading place is decision needed item 15.
- Muse recommendation only: Sequence page top Seq section. Recommendation is not approval.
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
- Loop brace is DFOS-style brace start bar and length bars, item 10 Choice A.
- Row 14 comment: retain playhead.
- Playhead follows real playback, item 11 Choice C1.
- Click ruler or cell places playhead there. Click during playback jumps sound and playhead there immediately.
- Play starts from placed playhead. Playhead snaps to bar start for ruler and cell click, Song play start, and Add at playhead.
- M silences whole track, whole track row dimmed, item 1 decided.
- Dimmed row must still show M, S, volume slider, track number, and track name.
- Right-click Arrange cell, choose mute, silences that cell only, cell dimmed, item 1 decided.
- Touch long-press Arrange cell opens same mute menu, item 6 decided Choice A.
- Whole-track silence and cell silence are separate.
- Left click Arrange cell Choice A, item 1: selects that song step, selected step editor and Inspector show that step, playhead moves to clicked bar, playback jumps there immediately if playing.
- Row 19 comment: M for mute.
- Row 19 comment: S for solo.
- Row 19 comment: volume slider for each track.
- Volume slider range 0 to 100 percent.
- Volume slider changes sequence track volume, item 2 decided Choice A.
- Every song step using that sequence hears same track volume.
- Existing track volume route is used.
- No per-step volume.
- Solo uses existing solo route.

### Inspector

- Row 20: Inspector on Song page adds `Selected step` card.
- Card shows step number, sequence number and name, repeats, bars, Tempo (BPM). Per-step Playback Loop/Once meaning removed by item 10.
- Card always matches selected step in Song panel.
- Item 4 final, Kramer exact words: "i don't understand your question. hide the load step sequence button and don't ask again".
- Hide Load Step Sequence button in Inspector Selected step card.
- Earlier row 20 Load Step Sequence wording is superseded, item 3. Do not revive that button or that meaning.
- Do not ask item 4 pieces 1 to 9 again.
- Antigravity must not show that button or invent a replacement.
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
- Component Kit location and content are items 16 and 17 decided below.
- Do not call Stitch without Kramer literal Go ahead for that exact Stitch task.

### Narrow screens

- Row 29 approved.
- Desktop layout keeps fixed 168px sidebar.
- Desktop layout keeps fixed 356px Inspector.
- Row 29 comment: stitch will make a narrow view version later.
- Narrow behaviour is item 18 Choice A: keep current narrow behaviour. Stitch narrow version later.

## Stock and DFOS facts, reference only

- Facts in this section are reference only.
- Reference facts are not approved scope.
- Do not copy DFOS scope into WingmanQOL from this section.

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
- Stock Save Project does not save WingmanQOL-only whole-song Loop or Play Once choice or loop brace.
- Stock Save Project does not save WingmanQOL-only track silencing.
- WingmanQOL-only Song data needs `.wmqol` sidecar.
- Removing microSD and booting stock loses WingmanQOL-only Song changes.
- Stock does not directly import a sequence from another project into Song.
- Stock song step has no own track properties.
- Changing a track inside a sequence changes every song step using that sequence.
- DFOS has 32 songs, each up to 64 steps.
- DFOS Song step has sequence, repeats, tempo, section name.
- DFOS Capture turns live-played sequences into song steps and repeats.
- DFOS Arrange has 16 track lanes, loop brace, playhead, track silence per step.
- DFOS Arrange can record into steps as they play.
- DFOS can export loop or whole song WAV and track stems.
- DFOS undo is SHIFT+minus, redo is SHIFT+plus, Menu B1 opens undo history.
- DFOS Last Session brings back work saved or not. Auto Save is a setting, off at first.
- DFOS saves song-step settings in DFOS project data. Stock does not understand DFOS song data.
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
- Undo and redo scope is item 8 Choice C: every companion change, history sidecar with fingerprint sync check.

## Real, model, sidecar status to report

Antigravity report must state status per control plainly:

- Real route reused: sequence select, track volume, mute, solo. Header Play and Stop controls removed item 21; Song play icon plays whole song from playhead and becomes Stop while playing.
- Model or sidecar: Song steps, repeats, tempo, whole-song Loop or Play Once and loop brace, drag arrange. No per-step Playback, item 10.
- Model or sidecar: right-click Add, Delete, Duplicate, Clear All, undo, redo.
- Model or sidecar: Arrange silencing and per-sequence mute recall.
- Removing honesty sentence and model badge changes wording only.
- Wording removal does not make Song changes stock playback.
- No placeholder added.
- Live MPC Sample behaviour stays unproven until Kramer tests on hardware.


## Per-control route table

Failure words column: exact words need Kramer approval where decision needed is written. Do not invent failure words.

| Control | Route | Saves where | Stock Save Project result | Failure words | Verification |
|---|---|---|---|---|---:|
| Header Play and Stop | Removed, item 21 | No Song data | No header transport controls | No words | 6 |
| Header Sequence picker | Existing selectSequence | Current sequence state | Stock sequence selection | Existing words | 6 |
| Song play icon | Plays whole song from placed playhead, becomes Stop while playing, item 21 | Song model route, report plainly | Whole-song Loop or Play Once and brace apply | Existing words | 52 |
| Add | Right-click/long-press menu, Add at playhead item 22 Choice B | Song sidecar model | WingmanQOL-only step not kept by stock | Existing words | 53 |
| Delete | Existing removeSongStep route, one selected step only | Song sidecar model | WingmanQOL-only step not kept by stock | Existing words | 22 |
| Duplicate | Menu, copies all step fields, after original, item 23 Choice A | Song sidecar model | WingmanQOL-only step not kept by stock | Existing words | 14, 54 |
| Clear All | Existing clearSong route, exact wording item 24 Choice A | Song sidecar model | WingmanQOL-only steps not kept by stock | `Clear the whole song chain?` | 23 |
| Drag step | Existing moveSongStep route, insert at target | Song sidecar model | WingmanQOL-only order not kept by stock | Decision needed from Kramer | 19 |
| Drag handle | Drag source, insert at target, not button | Song sidecar model | WingmanQOL-only order not kept by stock | Decision needed from Kramer | 20, 21 |
| Editor Sequence | Existing updateSongStep | Song sidecar model | WingmanQOL-only step not kept by stock | Decision needed from Kramer | 24, 25 |
| Editor Repeats | Existing updateSongStep | Song sidecar model | WingmanQOL-only repeats not kept by stock | Decision needed from Kramer | 26 |
| Editor Tempo | Existing updateSongStep | Song sidecar model | Per-step tempo not kept by stock | Decision needed from Kramer | 27 |
| Editor Playback | Removed, item 10 | No per-step Playback data | Per-step Loop or Once removed from selected step editor; whole-song Loop or Play Once and loop brace apply | No words | 28 |
| M whole track | Existing mute route, item 1 decided | Sequence track route, item 9 Choice C | Report real route result plainly | Decision needed from Kramer | 32, 33, 59 |
| S solo | Existing solo route | Sequence track route, item 9 Choice C | Report real route result plainly | Decision needed from Kramer | 34, 60 |
| Volume slider | Existing track volume route, sequence track volume | Sequence track volume route | Every step using sequence hears same volume | Decision needed from Kramer | 35, 61 |
| Cell mute | Right-click/long-press cell menu, item 1 decided | Song sidecar on step, item 9 Choice C | Cell silence WingmanQOL-only unless route proves stock | Decision needed from Kramer | 48, 59 |
| Left click cell | Selects step and places playhead at clicked bar, item 1 Choice A | Song selection and playhead state | Playback jumps there if playing | Existing words | 62 |
| Load Step Sequence button | Hidden, item 4 closed | No button shown | No replacement invented | No words | 37, 55-58 |
| New sequence | Existing createSequence, exact place item 15 | Stock sequence route | Stock sequence saved by stock route | Existing words | 38 |
| Rename sequence | Existing renameSequence, exact place item 15 | Stock sequence route | Stock name saved by stock route | Existing words | 38 |
| Undo and redo | Every companion change item 8 Choice C, history sidecar item 7 | Sidecar undo history | Undo history WingmanQOL-only | Decision needed from Kramer | 15-18, 63 |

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

## Walk decisions items 8 to 19, Mirror replica, repo desync fix

### Item 8 undo and redo scope, Choice C

- Undo and redo cover every companion change, not only Song.
- Included: Song steps, selected-step editor, M, S, volume, cell mute, Tracks, Mixer, Pad FX, Sample, Sequence, and other companion pages.
- Every control route saves old value and new value honestly.
- Undo history saves in sidecar with project fingerprint sync check from item 7.

### Item 9 silencing data, Choice C

- Cell mute saves in song sidecar on that song step.
- Whole track M and S save with sequence track route.
- Duplicate step copies all step fields item 23 Choice A, including cell silences, copy after original step.
- Delete step removes its cell silences.
- Whole track choices stay with sequence.
- Undo covers cell mute, M, S, and volume.

### Item 10 loop brace, Choice A match DFOS

- Whole song Loop or Play Once.
- Brace start bar and length bars are dragged in companion.
- Remove per-step Loop or Once meaning from selected step editor.
- Brace range repeats. Export loop uses brace range.
- Undo covers brace changes.

### Item 11 playhead, Choice C1

- Playhead follows real playback while playing.
- Click ruler or cell places playhead there.
- Click during playback jumps sound and playhead there immediately.
- Press Play starts from placed playhead.
- Playhead snaps to bar start.

### Item 12 per-step tempo, Choice A

- Each step can have own tempo or use sequence tempo.
- Per-step tempo saves in sidecar.
- Whole song Loop or Play Once with brace start and length.
- Stock Save Project does not keep per-step tempo or brace.
- Undo covers tempo and brace changes.

### Item 13 old section data

- Kramer exact words: "not launch yet, nothing to migrate. Don't ask until after launch about migrating old projects".
- Migration is after launch only.
- Do not ask migration questions before launch. Do not block Song UI work with migration.

### Item 14 Export removal, Choice A

- Remove Song panel Export control only.
- Export command route stays in code.
- No new Export place decided now.

### Item 15 New and Rename Seq section place

- Kramer decision: decide later for Seq page.
- Earlier comment stays: sequence rename and new are in Seq section.
- Exact Seq section place is not decided. Antigravity must not decide it.
- Song panel New and Rename removal stays.

### Item 16 Component Kit location, Choice B

- Component Kit goes into companion code.
- Kit controls are real reusable controls Antigravity must use.

### Item 17 Component Kit content and scope

- Kramer exact words: "I want you to recreate kit from current controls but also add other controls.such as sliders and knobs".
- Kramer exact words: "Break slider into vert and horz".
- Recreate kit from current WingmanQOL companion controls, in companion code, and add other reusable controls such as sliders and knobs.
- Horizontal slider and vertical slider are separate kit controls.
- Horizontal slider: drag left and right. Vertical slider: drag up and down.
- Both sliders use current colours and look, mouse drag, touch drag, keyboard arrows when focused, value readout where current control shows value, and undo.
- List horizontal and vertical sliders separately in build report and verification.
- Kit scope Choice A: all listed controls.
- Basic controls: button, toggle button, badge, banner, card or panel, typography, text input, number input, dropdown select, colour picker, link, details fold.
- Music controls: knob, horizontal slider, vertical slider or fader, encoder, pad, pad bank button, front-panel button, front-panel knob, front-panel fader, step grid cell, song step card, Arrange lane, Arrange cell or block, loop brace, playhead, timeline ruler, automation lane, automation point, slice strip and slice segment, trim bar and trim region, meter, tuner needle and cents scale, waveform or timeline canvas, Mirror screen, dialog or overlay, menu, tooltip, drag handle, list row, folder tree row, tab or page button, Inspector control cell, mute grid cell, track switch button, callout, config snippet box, sequence flash, disconnected screen.
- Layout artwork excluded: Mirror front-panel body, speaker block, wrist rest, logo area.
- Button types are separate kit controls: normal action, primary, danger, toggle, small, nudge, sidebar page, Follow unit, Song play and stop icon, menu item, banner dismiss, Connect, Mirror expand, Mirror B1/B2/B3, front-panel button, SHIFT lock, SHIFT main, pad bank, pad, step grid, song step, Arrange block, track switch, strip name, mute grid, file row, slice segment, link-style, disabled, submit.
- Temporary test-source coloured buttons are test-only, not final kit colours.
- Button and control states: normal, hover, pressed, on, selected, disabled, danger, primary, light on, SHIFT light.
- No Stitch call for kit content. No Stitch tokens spent.
- Danger red stays `#C62F36`. Offline system fonts stay.

### Mirror replica unchanged

- Kramer exact words: "Include instruction for antigrav.not to touch the mpc sample replica in Mirror. It remains unchanged".
- Antigravity must not restyle, move, resize, rename, replace, or rebuild Mirror replica body, screen, pads, front-panel buttons, knobs, fader, speaker block, wrist rest, logo area, labels, light behaviour, or click behaviour.
- This applies in Component Kit, Song UI, and DESIGN work.
- If kit work would touch Mirror replica code or styles, stop that part and report to Kramer instead of changing it.

### Item 18 narrow screen, Choice A

- Keep current narrow behaviour.
- Kramer comment: "stitch will make a narrow view version later."
- Do not remove current narrow rules in this work.

### Item 19 DESIGN application, Choice A

- Apply approved DESIGN colours, type sizes, spacing, and movement timing in companion styles.
- Write exact DESIGN values into repo handover documents.
- Danger red stays `#C62F36`, retain old danger red.
- Offline system fonts stay. No internet font loading.
- Mirror replica remains unchanged.

### Repo desync fix, item 20 decided

- GitHub is single truth.
- Muse and Antigravity do not touch local repo unless Kramer says so. Default is GitHub.
- Antigravity fetches latest GitHub review branch before starting.
- Antigravity verifies branch head and Song UI documents before starting.
- Antigravity sets exact commit identity before first commit: `CosmoK <15144977+Cosmo-K-444@users.noreply.github.com>`.
- Antigravity does not push old PC history.
- Muse writes repo documents and code through GitHub only after Kramer go-ahead.
- After GitHub write, Muse verifies head, parent, changed files, author, contributors, and main unchanged.
- Root cause plain: Muse guessed commit email from artist name.
- Root cause plain: builder identities were not locked in every clone and prompt.
- Root cause plain: Muse kept local clone as working truth after GitHub identity rewrite changed commit numbers.
- Root cause plain: recreating document commits through GitHub API left local and GitHub histories with same file contents but different commit numbers.
- No local refresh instruction. Local copies stay untouched unless Kramer says use local repo.

### Walk decisions items 21 to 24 and extras, 18 Dec 2026

- Item 21 Choice A: Song play icon plays whole song from placed playhead. Whole-song Loop or Play Once and loop brace repeat apply.
- Remove Play and Stop controls in header. Approved row 2 superseded.
- Stop place Choice A: Song play icon becomes Stop while playing. Click stop square stops playback, icon returns to play triangle.
- Item 22 Choice B: Add step at playhead. Inside a cell, whole cell and later cells shift right, song grows, no split, no replace. Empty song Add makes first step. Selected step does not decide Add position.
- Item 23 Choice A: Duplicate copies all step fields with new step identity: sequence, repeats, per-step tempo or sequence-tempo choice, cell silences. Whole-track M, S, and volume stay with sequence.
- Duplicate position Choice A: copy goes after original step, later steps shift right.
- Item 24 Choice A: Clear All confirm exact wording `Clear the whole song chain?`. Confirm clears whole song arrangement only; sequences, tracks, notes, and samples stay. Cancel keeps song. Undo brings song back.
- Delete removes one selected step only, later steps shift left, sequence stays, undo brings step back.
- Left click Arrange cell Choice A, item 1: selects step, editor and Inspector show step, playhead to clicked bar, playback jumps there if playing.
- Playhead snap Choice A: snaps to bar start.
- Drag existing step carries sequence, repeats, tempo choice, cell silences, and identity. Position only changes. Whole-track M, S, and volume stay with sequence. Loop brace stays song range; dragging a step does not move brace.
- Item 4 final, Kramer exact words: "i don't understand your question. hide the load step sequence button and don't ask again". Hide button in Inspector Selected step card. Do not ask again. Must not show button or invent replacement.

### Still open

- Exact Seq section place, item 15: Kramer decides later for Seq page. Antigravity must not decide.
- Narrow Stitch version later, item 18. Keep current narrow behaviour.
- Migration after launch only, item 13. Do not ask before launch.
