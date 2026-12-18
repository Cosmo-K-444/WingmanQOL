# Song UI unknown and block list

Date: 18 Dec 2026

## Rule

- Antigravity must not decide these items.
- Items 1 to 19 are decided below, except left click cell in item 2 and exact Seq place in item 15.
- Item 20 is decided by GitHub-default desync fix.
- Items 21 to 24 need Kramer decision.
- Muse recommendation is given for Kramer.
- Recommendation is not approval.
- Do not label any item optional.
- Do not add gates.
- Approve means change exactly as shown, including removals.

## Decision-needed items for Kramer

1. Mute meaning on Song track rows. Decided 18 Dec 2026.
   - Kramer exact words: "the M button silences the whole track, whole track is dimmed."
   - M silences the whole track.
   - Whole track row is dimmed.
   - Whole-track silence is separate from cell silence in item 2.

2. Arrange cell mute. Decided 18 Dec 2026, left click still open.
   - Kramer exact words: "Right click on the cell and mute silences that cell. That cell is dimmed."
   - Right-click cell, choose mute, silences that cell only.
   - That cell is dimmed.
   - Long-press cell opens same menu, item 6.
   - Left click cell meaning is still unresolved.
   - Decision needed from Kramer for left click cell only.
   - Antigravity must not invent left click cell meaning.

3. Volume slider route and meaning. Decided Choice A, 18 Dec 2026.
   - Volume slider changes sequence track volume.
   - Every song step using that sequence hears same track volume.
   - Existing track volume route is used.
   - No per-step volume.

4. Load Step Sequence route. Decided Choice B and insert Choice A, 18 Dec 2026.
   - Load Step Sequence also changes MPC Sample screen.
   - Correction: clicking it loads sequence into companion grid by adding sequence at playhead in Song Arrange.
   - Clicking it changes MPC Sample screen through fake SHIFT+SEQ route.
   - Route: existing `select_sequence` command, companion Sequence grid page, helper fake SHIFT+SEQ press.
   - Plain failure words if fake press route fails.
   - No invented direct hook.
   - Added sequence length is max number of bars in sequence.
   - If playhead is inside a cell, whole cell shifts right by added sequence bars.
   - Later cells shift right by same bars.
   - Song grows.
   - No split. No replace.
   - Decision-needed sub-list, Kramer not decided yet:
     - Playhead snap: bar, beat, or step start.
     - Added sequence repeats.
     - Added step tempo.
     - Added step Playback Loop or Once.
     - Selected step after add.
     - Cell silences copied, empty, or other rule.
     - Empty song behaviour.
     - Playhead at end behaviour.
     - Playing versus stopped behaviour.
     - Popup open behaviour.
     - Exact order: add sequence, select sequence, open grid, fake SHIFT+SEQ press.
     - Rollback if fake press fails after sequence already added.
     - Exact failure words, Kramer approval needed under no added text rule.
     - Page end state: stay on Song, open Sequence grid, or return to Song.

5. Drag handle exact behaviour. Decided Choice A, 18 Dec 2026.
   - Drag handle inserts at target step.
   - Example: drag Step 4 onto Step 2, Step 4 moves to position 2, old Step 2 and Step 3 shift right.
   - Drag starts after 6px movement.
   - Clicking drag handle does nothing.
   - Drag handle alone, drag dots only, no label, not a button.
   - No Hold or Hold off in Song UI.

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
    - Load Step Sequence adds at placed playhead.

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

21. Song play icon exact action.
    - Approved row 36: small play icon top right, no words.
    - Known current code: `playSong` plays song chain model route.
    - Unknown: icon plays whole song, selected step, or preview.
    - Muse recommendation: whole song, same as current Play song route.
    - Decision needed from Kramer.

22. Add step insertion point.
    - Known current code: `addSongStep` adds sequence step.
    - Unknown: Add inserts after selected step, at end, or before selected step.
    - Muse recommendation: after selected step; first step if song empty.
    - Decision needed from Kramer.

23. Duplicate step copy rule.
    - Known current visible Duplicate: adds same sequence step.
    - Cell silences copy decided item 9. Unknown: copy repeats, tempo, other step fields, insert place.
    - Muse recommendation: copy all step fields and silent track list; new step id.
    - Decision needed from Kramer.

24. Clear All confirm wording.
    - Known current code: confirm `Clear the whole song chain?`.
    - Unknown: keep exact wording or change to Song words.
    - Muse recommendation: keep exact current wording.
    - Decision needed from Kramer.

## Known routes, no Antigravity decision

- Header Play and Stop: existing transport actions.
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
- Load Step Sequence: decided item 4 route, `select_sequence`, companion Sequence grid, helper fake SHIFT+SEQ press, add sequence at playhead.
- New sequence: existing `createSequence`.
- Rename sequence: existing `renameSequence`.
- Sidecar: existing `.wmqol` sidecar read and write.
- Designer: separate app, not repo, not sidebar.
- Layout saving: removed, stays removed.
