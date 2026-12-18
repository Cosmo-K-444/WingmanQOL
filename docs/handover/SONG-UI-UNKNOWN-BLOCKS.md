# Song UI unknown and block list

Date: 18 Dec 2026

## Rule

- Antigravity must not decide these items.
- Items 1 to 7 are decided below, except left click cell in item 2.
- Item 8 onward needs Kramer decision, unless item says known route.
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

8. Undo and redo scope. Open, Kramer not decided.
   - Known current code: Song history snapshots Song steps only.
   - Choice A: song steps and selected-step editor only.
   - Choice B: song steps, editor, M whole-track mute, S solo, volume, cell mute.
   - Choice C: every companion change.
   - Unknown: section removal data in undo, one undo step per action list.
   - Work pack undo list is pending this decision, not decided behaviour.
   - Decision needed from Kramer.

9. Arrange silencing data model.
   - Known DFOS fact: silence one track at one song step without changing sequence.
   - Known current code: no per-step silent track field in `SongStep`.
   - Decided meaning: M whole track, cell mute one cell, volume sequence track volume.
   - Data table, decision needed where unknown is written:

     | Data | Meaning | Saves where | Duplicate | Delete | Clear All | Reload | Undo |
     |---|---|---|---|---|---|---|---|
     | Whole-track mute | M silences whole track row, row dimmed | Decision needed: sequence mute route, sidecar, or both | Decision needed | Decision needed | Decision needed | Decision needed | Item 8 |
     | Cell mute | One track at one step or repeat cell silenced, cell dimmed | Decision needed: silentTracks list per step is Muse recommendation only | Decision needed item 23 | Decision needed | Decision needed | Decision needed | Item 8 |
     | Solo | S solo through existing route | Decision needed: sequence solo route, sidecar, or both | Decision needed | Decision needed | Decision needed | Decision needed | Item 8 |
     | Volume | Sequence track volume, same every step using sequence | Existing track volume route | No per-step copy | No per-step copy | No per-step copy | Existing route result | Item 8 |

   - Unknown: sidecar field names, step id key, track id list, unmute cell rule, whole-track plus cell interaction, dimming precedence, solo with mute interaction.
   - Muse recommendation only: `silentTracks` list on each Song step for cell mute. Recommendation is not approval.
   - Decision needed from Kramer.

10. Loop brace data.
    - Known current code: each step mode is Loop or Once.
    - Unknown: brace covers all Loop steps, first to last Loop step, or separate loop start and length.
    - Muse recommendation: brace spans first Loop step to last Loop step; Once steps outside brace show plain marker.
    - Decision needed from Kramer.

11. Playhead data.
    - Known current code: `songCurrent`, `songNext`, `songPlaying`, transport playhead beat.
    - Unknown: exact bar position inside repeats, Once end state.
    - Muse recommendation: playhead at current step start plus transport beat inside current sequence.
    - Decision needed from Kramer.

12. Per-step tempo and Playback stock save.
    - Known fact: stock Save Project will not keep WingmanQOL-only per-step tempo and Playback.
    - Known current code: values in Song model and sidecar route.
    - Unknown: Kramer wants sidecar only, duplicate sequence route, or export route for stock survival.
    - Muse recommendation: sidecar only for this UI work; report limit plainly; no stock sequence rewrite.
    - Decision needed from Kramer.

13. Section removal impact.
    - Approved row 12 removes Section picker and Set section from Song panel.
    - Known current code: section saved through `set_song_arrange` sidecar blocks.
    - Unknown: old section data kept hidden, shown in Inspector, or removed from sidecar on save.
    - Muse recommendation: keep old section data in sidecar, do not show Section controls on Song panel, do not delete data silently.
    - Decision needed from Kramer.

14. Export to Sequence removal impact.
    - Approved row 13 removes Convert song to sequence and Export to Sequence.
    - Known current code: `flatten_song_to_sequence` command exists.
    - Unknown: command stays for MCP or other page, or removed everywhere.
    - Muse recommendation: remove Song panel control only; keep command route unless Kramer says remove everywhere.
    - Decision needed from Kramer.

15. New and Rename Seq section exact place.
    - Kramer comment: sequence rename and new are in Seq section.
    - Known current code: New sequence and Rename current live in `SequencesSongPanel`.
    - Unknown: exact Sequence page panel and heading named Seq section.
    - Muse recommendation: Sequence page top Seq section with sequence picker, New sequence, Rename current.
    - Decision needed from Kramer.

16. Component Kit file location.
    - Approved row 27 adds Component Kit section and files in design record.
    - Known fact: five files exist inside Stitch as embedded variants.
    - Known fact: no `components/` folder in WingmanQOL repo.
    - Unknown: files go in repo root `components/`, `docs/handover/components/`, or design record only.
    - Muse recommendation: `docs/handover/components/` so companion runtime does not ship design sticker sheets.
    - Decision needed from Kramer.

17. Component Kit content source.
    - Known Stitch variants: badge, banner, button, card, typography.
    - Unknown: copy embedded Stitch HTML, recreate from current Wingman styles, or write index only.
    - Block: copying Stitch HTML needs Stitch download task and Kramer Go ahead for Stitch call.
    - Muse recommendation: recreate five sticker sheets from current Wingman colours and controls, offline, system fonts.
    - Decision needed from Kramer.

18. Narrow screen behaviour.
    - Approved row 29 keeps fixed 168px sidebar and 356px Inspector desktop layout.
    - Kramer comment: stitch will make a narrow view version later.
    - Known current code: narrow rules stack Inspector and turn sidebar into sideways strip.
    - Unknown: remove narrow rules now, keep current narrow rules until Stitch narrow version, or sideways scroll desktop frame.
    - Muse recommendation: keep current narrow rules until Stitch narrow version arrives; desktop fixed widths stay exact.
    - Decision needed from Kramer.

19. DESIGN colours, type, movement application.
    - Approved rows 25 and 26 add colour names, display 26px, micro 12px, 120ms and 60ms movement.
    - Known current DESIGN.md outside repo was rolled back to pre-build state.
    - Unknown: update repo DESIGN record, companion styles only, or both.
    - Muse recommendation: companion styles plus repo design record in handover docs; danger red stays `#C62F36`.
    - Decision needed from Kramer.

20. PC Antigravity clone refresh method.
    - Known GitHub review branch: `antigravity-20261218`, head before reconciliation fix `29f08f6636d97a9ea662f82bb46781764e6ff082`.
    - Known docs push used rewritten history on top of `173d390`.
    - Known PC Antigravity clone and local Muse clone hold old diverged history.
    - Block: Antigravity must not start from old diverged clone and push as-is.
    - Unknown narrowed to PC clone refresh method only: fetch and reset branch, fresh clone in same folder, or fresh clone in new folder named by Kramer.
    - Muse recommendation: fresh clone from GitHub review branch, then confirm branch, head, clean tree.
    - Decision needed from Kramer.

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
    - Unknown: copy repeats, tempo, Playback, silent tracks, section data.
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
