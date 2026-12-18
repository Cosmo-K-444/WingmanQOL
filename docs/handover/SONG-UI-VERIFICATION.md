# Song UI verification steps

Date: 18 Dec 2026

## Rules

- Run checks step by step.
- Report pass or fail for each numbered step.
- Do not skip a failed step silently.
- Do not add gates.
- Do not label any approved item optional.
- Unknown or block items are in `SONG-UI-UNKNOWN-BLOCKS.md`.
- Stop and ask Kramer for listed decision-needed items.
- Do not guess.

## Before Antigravity build

1. Check branch name.
   - Pass: branch is the branch Kramer named for Antigravity work.
   - Fail: wrong branch. Stop and report.
2. Check head.
   - Pass: head matches refreshed rewritten GitHub history.
   - Fail: old diverged local history. Stop and report.
3. Check working tree.
   - Pass: clean tree before build, or only Kramer-approved doc changes listed.
   - Fail: unexplained changed files. Stop and report.
4. Read work pack.
   - Pass: `SONG-UI-ANTIGRAVITY-WORK.md` read.
   - Pass: `SONG-UI-UNKNOWN-BLOCKS.md` read.
   - Pass: mockup HTML and PNG opened.
5. Check decision-needed items.
   - Pass: Kramer decisions recorded for items Antigravity will touch.
   - Fail: decision missing. Stop and ask Kramer.

## Header and sidebar checks

6. Open companion.
   - Pass: header shows small logo plus WingmanQOL.
   - Pass: Play button shows icon plus `Play`.
   - Pass: Stop button shows icon plus `Stop`.
   - Pass: Sequence picker shows number first.
   - Fail: symbol-only Play or Stop.
   - Fail: sequence picker has no number first.
7. Check sidebar.
   - Pass: sidebar brand is small WingmanQOL pill.
   - Pass: page order exact.
   - Pass: no Follow note under page list.
   - Pass: no UI Designer entry.
   - Fail: Follow note still visible.
   - Fail: designer entry in sidebar.
8. Check page bottom.
   - Pass: no footer.
   - Fail: footer version or connection note still visible.
9. Check wrong Stitch facts absent.
   - Pass: no `v0.9-alpha`.
   - Pass: no firmware `1.4.2`.
   - Pass: no Reconnect button.
   - Fail: any wrong Stitch fact copied.

## Song panel checks

10. Open Song page.
    - Pass: title exact `Song`.
    - Pass: summary shows steps and total bars.
    - Pass: small play icon top right, no words.
    - Pass: no model badge.
    - Pass: no long honesty sentence.
    - Pass: no visible drag, right-click, keyboard hint text under song steps.
    - Pass: mouseover `Song` title shows tooltip with those exact existing words.
    - Pass: no `Hold` or `Hold off` anywhere on Song page.
    - Fail: title says DFOS Arrange.
    - Fail: SHIFT+PAD12 note in summary.
11. Check removed controls absent on Song page.
    - Pass: no visible Add, Delete, Duplicate, Move Left, Move Right, Clear All.
    - Pass: no Song-panel Stop, Undo, Redo buttons.
    - Pass: no Section picker.
    - Pass: no `Set section`.
    - Pass: no `Open step sequence`.
    - Pass: no Convert song to sequence box.
    - Pass: no `Export to Sequence`.
    - Pass: no `New sequence` on Song page.
    - Pass: no Rename current on Song page.
    - Pass: no second Song chain list.
    - Pass: no Play song or Clear song in second list.
    - Pass: no `Clear all mutes`.
    - Pass: no recall note.
    - Pass: no R button.
    - Pass: no PLUG, S TAKE, Add track.
12. Check step maths.
    - Use mockup maths or known test data.
    - Pass: step bars equal sequence bars × repeats.
    - Pass: total bars equal sum of step bars.
    - Pass: ruler spans match step bars.
    - Pass: Arrange blocks match ruler spans.
    - Fail: blocks stop early or total disagrees.

## Right-click, drag, keyboard checks

13. Right-click a song step.
    - Pass: step becomes selected.
    - Pass: menu shows Add, Delete, Duplicate, Clear All.
    - Pass: touch long-press step opens same menu.
    - Fail: browser menu only, or menu missing item.
14. Use Duplicate from menu.
    - Pass: step count goes up by one.
    - Pass: copy sits after selected step.
    - Pass: copy keeps sequence, repeats, tempo, playback.
15. Press Ctrl+Z.
    - Pass: duplicate removed.
    - Pass: selected step still valid.
16. Press Ctrl+Shift+Z.
    - Pass: duplicate returns.
17. Press Ctrl+Z, then Ctrl+Y.
    - Pass: undo then redo both work.
18. Type in Repeats input, press Ctrl+Z.
    - Pass: Song undo does not run while typing.
    - Fail: Song step changes while editing text.
19. Drag one step onto another step.
    - Pass: dragged step inserts at target step position.
    - Pass: steps after target shift right.
    - Pass: drag starts after 6px movement.
    - Pass: ruler order changes.
    - Pass: Arrange blocks order changes.
    - Pass: editor and Inspector still show selected step.
20. Drag drag handle in selected step editor onto a top step.
    - Pass: drag handle is drag dots alone, no label, not a button element.
    - Pass: selected step inserts at target step position.
    - Pass: steps after target shift right.
    - Pass: drag starts after 6px movement.
21. Click drag handle without dragging.
    - Pass: nothing changes.
    - Pass: step order does not change.
22. Use Delete from right-click menu.
    - Pass: selected step removed.
    - Pass: nearest remaining step selected.
23. Use Clear All from right-click menu.
    - Pass: plain confirm appears first.
    - Pass: cancel keeps song.
    - Pass: confirm clears song and shows empty state.

## Selected step editor checks

24. Select each step in turn.
    - Pass: editor Sequence matches selected step.
    - Pass: Repeats matches selected step.
    - Pass: Tempo (BPM) matches selected step.
    - Pass: Playback matches selected step.
    - Pass: no visible editor note text under selected step editor.
    - Pass: mouseover `Selected step` editor title shows step bars maths and New sequence and Rename Seq section words.
    - Pass: Inspector Selected step card matches same step, with no Hold row.
    - Fail: editor and Inspector disagree.
25. Change Sequence in editor.
    - Pass: step card name changes.
    - Pass: total bars recalculates.
    - Pass: Arrange blocks recalculate.
26. Change Repeats.
    - Pass: step bars and total bars recalculate.
    - Pass: ruler and blocks recalculate.
27. Change Tempo (BPM).
    - Pass: value saves in Song model or sidecar route named in report.
    - Pass: report states stock Save Project limit plainly.
28. Change Playback Loop and Once.
    - Pass: loop brace updates.
    - Pass: selected step mode updates everywhere.

## Arrange checks

29. Count track rows.
    - Pass: no visible hint text beside `Arrange` title.
    - Pass: mouseover `Arrange` title shows tooltip with exact existing words.
    - Pass: 16 rows.
    - Pass: every row has track number and name.
    - Pass: every row has M, S, volume slider.
    - Fail: rows 8 to 16 empty with no controls.
30. Check loop brace.
    - Pass: brace covers Loop steps.
    - Pass: Once steps are outside brace or marked plainly.
31. Check playhead.
    - Pass: playhead shows current step or bar from real song state.
    - Pass: Stop returns playhead to start or plain stopped state.
    - Fail: fake playhead moves with no song state.
32. Click M on one track.
    - Pass: whole track is silenced.
    - Pass: whole track row dims.
    - Pass: M shows on state.
33. Click M again.
    - Pass: row returns to normal brightness.
    - Pass: M shows off state.
34. Click S on one track.
    - Pass: S shows on state.
    - Pass: solo meaning matches existing route.
35. Move volume slider.
    - Pass: percent value updates.
    - Pass: sequence track volume changes.
    - Pass: every song step using that sequence hears same track volume.
    - Pass: existing track volume route is used.
    - Pass: no per-step volume is created.
    - Pass: report states real, model, or sidecar status.

## Inspector checks

36. Open Song page Inspector.
    - Pass: Selected step card visible.
    - Pass: Mirror section still visible.
    - Pass: real Mirror controls remain.
    - Fail: Mirror replaced by empty Stitch box.
37. Click Load Step Sequence.
    - Pass: button words exact `Load Step Sequence`.
    - Pass: sequence is added at playhead in Song Arrange.
    - Pass: added length is max number of bars in sequence.
    - Pass: playhead inside cell shifts whole cell right by added bars.
    - Pass: later cells shift right, song grows, no split, no replace.
    - Pass: Sequence grid page opens with selected step sequence loaded.
    - Pass: MPC Sample screen changes through fake SHIFT+SEQ route.
    - Pass: fake press failure shows plain failure words.
    - Pass: header Sequence picker shows same sequence number first.

## Seq section checks

38. Open Sequence page Seq section.
    - Pass: `New sequence` present in Seq section.
    - Pass: Rename current present in Seq section.
    - Pass: New sequence uses existing create route.
    - Pass: Rename uses existing rename route.
    - Fail: New or Rename only on Song page.

## Design checks

39. Check colours.
    - Pass: extra colour names present in styles or design record.
    - Pass: danger red is `#C62F36`.
    - Fail: danger red is `#D1595E`.
40. Check type and movement.
    - Pass: display 26px defined.
    - Pass: micro 12px defined.
    - Pass: state movement 120ms defined.
    - Pass: pad press movement 60ms defined.
    - Pass: system fonts only.
    - Fail: internet font, Tailwind, or icon load added.
41. Check Component Kit.
    - Pass: section and files match Kramer decision in unknown list.
    - Pass: badge, banner, button, card, typography all named.
    - Fail: invented content with no Kramer decision.
42. Check narrow width.
    - Pass: behaviour matches Kramer decision in unknown list.
    - Pass: report states phone result plainly.
    - Fail: Antigravity invented narrow layout.

## Build and package checks, only if Kramer instructs Antigravity build

43. Companion build.
    - Pass: build succeeds.
    - Fail: report exact error, do not claim ready.
44. MCP test.
    - Pass: MCP test succeeds.
    - Fail: report exact failing tool or count.
45. Version labels.
    - Pass: version labels match Kramer named version.
    - Fail: mixed version labels.
46. LF packaging scan.
    - Pass: no CR byte in autorun.sh, scripts, configs, companion index.
    - Pass: zip entries use forward slashes only.
    - Pass: mod-pins.conf generated after LF normalization.
    - Pass: pin format hash, two spaces, relative path, no asterisk.
47. Git status.
    - Pass: changed files listed plainly.
    - Pass: no commit unless Kramer said go ahead for that commit.
    - Pass: no merge unless Kramer said `merge into main`.
    - Pass: no push or install unless Kramer separately instructed it.

48. Right-click Arrange cell and choose mute.
    - Pass: that cell only is silenced.
    - Pass: that cell dims.
    - Pass: whole track row does not dim from cell mute alone.
    - Pass: touch long-press cell opens same mute menu.
49. Save and reload Song sidecar with matching project.
    - Pass: song steps load.
    - Pass: undo history loads.
    - Pass: old undo works.
    - Pass: report states exact project facts fingerprint uses.
50. Load Song sidecar after project changed outside WingmanQOL.
    - Pass: fingerprint mismatch is detected.
    - Pass: song steps show if sequences still exist.
    - Pass: old undo is turned off.
    - Pass: plain warning shown.
51. Load Song sidecar with missing sequence, damaged sidecar, or missing fingerprint.
    - Pass: missing sequence step is marked missing, not deleted silently.
    - Pass: damaged sidecar or missing fingerprint turns undo off.
    - Pass: plain warning shown.

## Kramer hardware test steps, after install only if Kramer authorises install

1. Open companion and check header Play and Stop words.
2. Open Song and check title, summary, play icon, no model badge.
3. Right-click a step and check menu items.
4. Duplicate, Ctrl+Z, Ctrl+Shift+Z.
5. Drag a step and check order, ruler, blocks.
6. Drag drag handle and check selected step moves.
7. Mouseover Song, Selected step, and Arrange titles and check tooltips.
8. Check Arrange 16 rows, M, S, volume slider, dimmed silenced row.
9. Click Load Step Sequence and check sequence added at playhead, grid sequence, MPC Sample screen change.
10. Open Sequence page and check New and Rename in Seq section.
