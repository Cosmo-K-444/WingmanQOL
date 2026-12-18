# Song UI unknown and block list

Date: 18 Dec 2026

## Rule

- Antigravity must not decide these items.
- Items 1 to 24 are decided below, except exact Seq place in item 15, which Kramer decides later for Seq page.
- Item 20 is decided by GitHub-default desync fix.
- Item 4 is closed: hide Load Step Sequence button, do not ask again.
- Muse recommendation is given for Kramer.
- Recommendation is not approval.
- Do not label any item optional.
- Do not add gates.
- Approve means change exactly as shown, including removals.

## Decision-needed items for Kramer

1. Mute meaning on Song track rows, Arrange cell mute, and left click. Decided 18 Dec 2026.
   - Kramer exact words: "the M button silences the whole track, whole track is dimmed. Right click on the cell and mute silences that cell. That cell is dimmed."
   - M silences the whole track.
   - Whole track row is dimmed.
   - Whole-track silence is separate from cell silence.
   - Right-click cell, choose mute, silences that cell only.
   - That cell is dimmed.
   - Long-press cell opens same menu, item 6.
   - Left click cell Choice A: selects that song step, selected step editor and Inspector show that step, playhead moves to clicked bar, playback jumps there immediately if playing.
   - Playhead snaps to bar start.

2. Volume slider route and meaning. Decided Choice A, 18 Dec 2026.
   - Volume slider changes sequence track volume.
   - Every song step using that sequence hears same track volume.
   - Existing track volume route is used.
   - No per-step volume.

3. Old Load Step Sequence meaning. Superseded 18 Dec 2026 by item 4.
   - Earlier row 20 Load Step Sequence wording is superseded.
   - Earlier meaning was Load Step Sequence also changes MPC Sample screen, and clicking it will load the sequence into the grid.
   - Do not revive that button or that meaning. Item 4 hides the button.

4. Load Step Sequence button. Closed 18 Dec 2026, hide button.
   - Kramer exact words: "i don't understand your question. hide the load step sequence button and don't ask again".
   - Hide Load Step Sequence button in Inspector Selected step card.
   - Do not ask item 4 pieces 1 to 9 again.
   - Antigravity must not show that button or invent a replacement.
   - No Load Step missing pieces remain as decision needed.

5. Drag handle exact behaviour. Decided Choice A, 18 Dec 2026.
   - Drag handle inserts at target step.
   - Example: drag Step 4 onto Step 2, Step 4 moves to position 2, old Step 2 and Step 3 shift right.
   - Drag starts after 6px movement.
   - Clicking drag handle does nothing.
   - Drag handle alone, drag dots only, no label, not a button.
   - No Hold or Hold off in Song UI.
   - Drag existing step carries sequence, repeats, tempo choice, cell silences, and step identity. Position only changes.
   - Whole-track M, S, and volume stay with sequence. Loop brace stays song range; dragging a step does not move brace.

6. Right-click menu on touch devices. Decided Choice A, 18 Dec 2026.
   - Long-press opens same menu as right-click.
   - Step menu: Add, Delete, Duplicate, Clear All.
   - Arrange cell menu: mute cell.
   - No visible step buttons return.

7. Song steps, undo history, and loading sync check. Decided Choice B, 18 Dec 2026.
   - Song steps save in WingmanQOL sidecar file beside project.
   - Undo history also saves in sidecar file.
   - On loading, WingmanQOL checks project fingerprint against sidecar fingerprint.
   - Fingerprint means short check code made from project facts WingmanQOL can read.
   - If fingerprints match, song steps load and old undo works.
   - If fingerprints do not match, song steps show if sequences still exist, old undo is turned off, plain warning shown.
   - Missing sequence step is marked missing, not deleted silently.
   - Damaged sidecar or missing fingerprint: undo turned off, plain warning shown.
   - Antigravity report must state exact project facts fingerprint uses.
   - No silent claim that every note was checked unless WingmanQOL read every note.

8. Undo and redo scope. Decided Choice C, 18 Dec 2026.
   - Undo and redo cover every companion change, not only Song.
   - Included: Song steps, editor, M, S, volume, cell mute, Tracks, Mixer, Pad FX, Sample, Sequence, other companion pages.
   - Every route saves old value and new value honestly.
   - Undo history sidecar with fingerprint sync check, item 7.

9. Arrange silencing data model. Decided Choice C, 18 Dec 2026.
   - Cell mute saves in song sidecar on that song step.
   - Whole track M and S save with sequence track route.
   - Duplicate copies cell silences. Delete removes cell silences.
   - Whole track choices stay with sequence.
   - Undo covers cell mute, M, S, volume.
   - Data table:

     | Data | Meaning | Saves where | Duplicate | Delete | Reload | Undo |
     |---|---|---|---|---|---|---|
     | Whole-track mute | M silences whole track row, row dimmed | Sequence track route | Stays with sequence | Stays with sequence | Sequence route result | Item 8 |
     | Cell mute | One track at one step or repeat cell silenced, cell dimmed | Song sidecar on step | Copies cell silences | Removes cell silences | Sidecar | Item 8 |
     | Solo | S solo | Sequence track route | Stays with sequence | Stays with sequence | Sequence route result | Item 8 |
     | Volume | Sequence track volume | Existing track volume route | No per-step copy | No per-step copy | Existing route result | Item 8 |

10. Loop brace data. Decided Choice A match DFOS, 18 Dec 2026.
    - Whole song Loop or Play Once.
    - Brace start bar and length bars dragged in companion.
    - Remove per-step Loop or Once meaning from selected step editor.
    - Brace range repeats. Export loop uses brace range.
    - Undo covers brace changes.

11. Playhead data. Decided Choice C1, 18 Dec 2026.
    - Playhead follows real playback.
    - Click ruler or cell places playhead there.
    - Click during playback jumps sound and playhead there immediately.
    - Play starts from placed playhead.
    - Playhead snaps to bar start for ruler and cell click, Song play start, and Add at playhead.

12. Per-step tempo and whole song loop. Decided Choice A, 18 Dec 2026.
    - Per-step tempo or sequence tempo.
    - Per-step tempo saves in sidecar.
    - Whole song Loop or Play Once with brace start and length.
    - Stock Save Project does not keep per-step tempo or brace.
    - Undo covers tempo and brace.

13. Section removal and old data. After launch only, 18 Dec 2026.
    - Kramer exact words: "not launch yet, nothing to migrate. Don't ask until after launch about migrating old projects".
    - Do not ask migration questions before launch.
    - Do not block Song UI work with migration.

14. Export removal. Decided Choice A, 18 Dec 2026.
    - Remove Song panel Export control only.
    - Export command route stays in code.
    - No new Export place decided now.

15. New and Rename Seq section exact place. Decide later for Seq page, 18 Dec 2026.
    - Kramer comment: sequence rename and new are in Seq section.
    - Exact Seq section place is not decided.
    - Antigravity must not decide exact place.
    - Song panel New and Rename removal stays.

16. Component Kit location. Decided Choice B, 18 Dec 2026.
    - Component Kit in companion code.
    - Real reusable controls Antigravity must use.
    - Mirror replica remains unchanged, see work pack.

17. Component Kit content and scope. Decided 18 Dec 2026.
    - Kramer exact words: "I want you to recreate kit from current controls but also add other controls.such as sliders and knobs".
    - Kramer exact words: "Break slider into vert and horz".
    - Recreate from current controls plus other controls such as sliders and knobs.
    - Horizontal slider and vertical slider separate.
    - Kit includes all listed controls, Choice A. Full control and button type list is in work pack.
    - Layout artwork excluded: Mirror front-panel body, speaker block, wrist rest, logo area.
    - Mirror replica unchanged instruction is in work pack.
    - No Stitch call. Danger red `#C62F36`. Offline system fonts.

18. Narrow screen behaviour. Decided Choice A, 18 Dec 2026.
    - Keep current narrow behaviour.
    - Kramer comment: "stitch will make a narrow view version later."

19. DESIGN colours, type, movement application. Decided Choice A, 18 Dec 2026.
    - Apply DESIGN in companion styles and repo record.
    - Exact values in repo handover documents.
    - Danger red stays `#C62F36`.
    - Offline system fonts. Mirror replica unchanged.

20. Repo desync fix. Decided GitHub default, 18 Dec 2026.
    - Kramer exact words: "From now on, don't touch local repo unless i say so. Default.is github."
    - GitHub is single truth.
    - Antigravity fetches latest GitHub review branch before starting, verifies head and documents, sets exact identity before first commit, does not push old PC history.
    - Muse writes GitHub only after go-ahead and verifies head, parent, files, author, contributors, main unchanged.
    - Root cause and full instruction are in work pack.
    - No local refresh instruction.

21. Song play icon exact action. Decided Choice A, 18 Dec 2026.
    - Song play icon plays whole song from placed playhead.
    - Whole-song Loop or Play Once and loop brace repeat apply.
    - Kramer exact words: "Choice a, and remive the play stop controls in the header" [sic].
    - Remove Play and Stop controls in header. Approved row 2 superseded.
    - Stop place Choice A: Song play icon becomes Stop while playing. Click stop square stops playback, icon returns to play triangle.

22. Add step insertion point. Decided Choice B, 18 Dec 2026.
    - Add step at playhead.
    - Inside a cell, whole cell and later cells shift right, song grows, no split, no replace.
    - Empty song Add makes first step.
    - Selected step does not decide Add position.

23. Duplicate step copy rule. Decided Choice A, 18 Dec 2026.
    - Duplicate copies all step fields with new step identity: sequence, repeats, per-step tempo or sequence-tempo choice, cell silences.
    - Whole-track M, S, and volume stay with sequence.
    - Duplicate position Choice A: copy goes after original step, later steps shift right.

24. Clear All confirm wording. Decided Choice A, 18 Dec 2026.
    - Keep exact wording `Clear the whole song chain?`.
    - Confirm clears whole song arrangement only. Sequences, tracks, notes, and samples stay.
    - Cancel keeps song. Undo brings song back.
    - Delete removes one selected step only, later steps shift left, sequence stays, undo brings step back.

## Known routes, no Antigravity decision

- Header Play and Stop controls removed, item 21. Song play icon plays whole song from playhead and becomes Stop while playing.
- Header Sequence picker: existing `selectSequence`.
- Song step select: existing `songSelected` state.
- Song step update: existing `updateSongStep`.
- Song step move: existing `moveSongStep`.
- Song step remove: existing `removeSongStep`.
- Clear song: existing `clearSong`.
- Play song: existing `playSong`.
- Track volume: existing `setTrack` volume route.
- Mute: existing `setMutes` and `setTrack` mute route.
- Solo: existing `setSolo` and `setTrack` solo route.
- Load Step Sequence button hidden, item 4 closed. Do not show button, do not invent replacement, do not ask again.
- New sequence: existing `createSequence`.
- Rename sequence: existing `renameSequence`.
- Sidecar: existing `.wmqol` sidecar read and write.
- Designer: separate app, not repo, not sidebar.
- Layout saving: removed, stays removed.
