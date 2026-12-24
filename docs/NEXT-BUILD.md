# WingmanQOL next build list

Included in 0.12.2-tile-format-fix after Kramer said “go ahead, build and install 0.12.2-tile-format-fix” on 14 December 2026. Hardware check still pending after reboot.

## Inspector mirror scaling and visibility — included in 0.12.2

Added 14 December 2026 after Kramer reported the inspector mirror does not scale nicely and said: “add to next build, also the inspector can be hidden, not just expanded.”

1. Widen the inspector enough for the MPC screen at exact size, about 352 to 360 pixels including padding.
2. Show the inspector mirror at exactly 320 by 240 pixels, centred, with no non-integer stretching.
3. Keep sharp pixel rendering at exact 1x scale.
4. Add click-to-expand mirror view at exactly 640 by 480 pixels, a clean 2x scale.
5. If the browser window is too narrow for 320 pixels, scale down smoothly instead of using sharp pixel rendering.
6. Allow the whole inspector to be hidden, not only expanded, with a clear way to show it again.
7. Preserve B1 to B3 on top and K1 to K3 and encoder below the inspector mirror.
8. Standalone impact: companion-only layout change; standalone MPC Sample use unaffected.

## Animated boot logo wings — next build only

Added 14 December 2026. Kramer asked: “for the boot up logo, can you animate the wings moving? add for next build only”.

1. Investigate whether the stock splash route can show a short sequence of 320 by 240 frames without delaying boot or risking the stock launch.
2. Animate only the wing movement; keep the approved WingmanQOL logo, MPC body, pads, waveform, and wordmark recognisable.
3. Keep the animation short and smooth, then settle on the approved static logo.
4. Fall back to the current static splash if frame sequencing is unsupported, too slow, or unsafe.
5. Do not block supervisor startup, helper arming, MAC pinning, or stock launch on animation completion.
6. Standalone impact: boot-screen presentation only; standalone workflow unchanged after boot.
7. Logged only. Do not build or install until Kramer says “go ahead” for the exact next build.
8. Make the MPC Sample and wing smaller in the 320 by 240 boot frame so the wing is not clipped at the edge, with clear margin on all sides during the full wing movement.
9. Use the full unclipped wing from the approved logo artwork, scaled smaller with margin; do not reuse the current splash crop where the wing tip is already clipped.
10. Mirror the wing on the left side as well and animate both wings symmetrically, keeping both wing tips unclipped with margin.
11. Centre the MPC Sample body and both wings in the 320 by 240 boot frame.
12. After two wing flaps, zoom the WingmanQOL title into the middle of the boot frame and hold it briefly before stock appears.
13. Title zoom is out-to-in: it starts larger and settles into the middle, while the logo itself stays static during the title zoom.
14. Wing flapping must fully stop and hold static before the title zoom starts; no wing movement during the title zoom.
15. Correction: wings keep flapping while the title zooms out-to-in; the MPC body stays static, only the wings move.
16. Title styling: red border/outline around Wingman, white border/outline around QOL.
17. Wingman border is a darker red shade, closer to the deep wing red.
18. Wings use a darker red shade as well, matching the darker Wingman border.
19. Wing darkening must cover the whole wing uniformly, with no lighter red patches remaining.
20. Wing darkening must preserve feather detail and shading; do not flatten the wings to a solid dark red.
21. LOCKED 14 Dec 2026 by Kramer: "ok lock in this one." Reference preview: assets/wingmanqol-animated-boot-logo-locked-preview.gif. Final sequence: centred smaller MPC Sample with mirrored left and right wings, both wings unclipped and uniformly darker red including inner/top-corner parts, feather separator lines kept, two wing flaps, then WingmanQOL title zooms out-to-in into the middle while wings keep flapping and the MPC body stays static; Wingman cream with darker red border, QOL red with white border; hold briefly before stock. Next build only, not built or installed yet.
22. For the next build, change all logos in the companion app to the final static frame of the locked animated logo. Reference frame saved as assets/wingmanqol-logo-final-static-frame.png. This includes sidebar/header logo, favicon and touch icons, and any other companion logo use; regenerate icon sizes from that frame. Next build only, not built or installed yet.
23. For the next build, change all bounded knobs in the companion app to start at 7:00, with maximum at 5:00 and centre at 12:00. Leave endless knobs alone: no bounded arc, continuous wrap, relative steps.
24. Title position correction: WingmanQOL title zooms out-to-in at the lower third of the logo, not the middle. Locked preview and final static frame updated accordingly.
25. LOCKED 14 Dec 2026 by Kramer: lower-third title version is the final animated boot logo. Use its final static frame for all logos in the companion app in the next build. Reference: assets/wingmanqol-animated-boot-logo-locked-preview.gif and assets/wingmanqol-logo-final-static-frame.png.
26. Hardware result 14 Dec 2026: Kramer rebooted 0.12.2-tile-format-fix and reported "mirror is qorking, no issues noted" [sic]. Mirror auto-login/tile fix is hardware-proven for this reboot check. Remaining proof order: SHIFT-held safe combinations, synthetic double STOP against long samples, browser audio monitoring, decoy throwaway proof separate and last.
27. For the next build, redesign the companion Mirror page as an outline drawing of the MPC Sample front panel, with the screen, buttons, knobs, encoder, fader, pads and transport placed in their original device positions, so controls are found by physical location rather than grouped button lists. Keep SHIFT-held combinations and Double STOP accessible without breaking the device layout.
28. In the new Mirror device-layout, SHIFT-held is controlled by a clickable lock icon on top of the SHIFT button itself: lock closed means SHIFT held for combinations, lock open means normal single presses. No separate SHIFT on/off button group.
29. Touch behaviour for new Mirror layout: holding SHIFT with one finger (not locked) while tapping other buttons/pads with another finger must work as a real SHIFT-held combination, releasing in the correct order. Lock icon remains for mouse/single-finger use. Prevent page scroll/zoom gestures from stealing the hold.
30. Remove the separate Double STOP button in the new Mirror layout. Double-pressing the STOP button itself, in its original device position, must trigger the synthetic double STOP silence action, matching the device workflow.
31. When SHIFT is locked in the new Mirror layout, do not relabel buttons with SHIFT+ prefixes. Keep each button's original label and show the locked state by making the buttons a lighter shade; return them to normal shade when SHIFT is unlocked.
32. Hardware result 14 Dec 2026: companion SHIFT-held + SEQ opened Seq A01 screen with Preview and Erase at top, Pad A13 event, 4 Bars, 1/16 and Velocity. SHIFT+SEQ combination proven; do not press Erase during proof.
33. Hardware result 14 Dec 2026: companion SHIFT-held + SAMPLE opened Input Config with Source Mic, Monitor Auto, Threshold -40 dB, Rec Length Free, Rec Input Effects Off. SHIFT+SAMPLE proven. SHIFT-held combination route proven on SEQ and SAMPLE.
34. Hardware result 14 Dec 2026: Kramer reported synthetic Double STOP made a long sample "stop immediately". Synthetic double STOP silence proven.
35. Browser audio monitor fault 14 Dec 2026: Kramer pressed List audio inputs and nothing visibly happened. Next build must show status/error inside the Browser audio monitor panel itself, request input permission before listing labels, and plainly handle browsers blocking audio-input access on the plain HTTP USB address. Do not leave silent failure.
36. Browser audio proof stopped 14 Dec 2026: after List audio inputs, top banner still only showed set_companion_page applied:false and Input stayed empty. Browser audio monitoring is not proven; fix panel status and secure-context handling before retest.
37. Browser audio redesign (Kramer, 14 Dec 2026, supersedes separate monitor panel): remove the Browser audio monitor section and default to browser audio. On first companion open, browser should ask for audio-input permission straight away. Routing page detects whether permission is granted and simply says "Browser output"; otherwise show a "Use browser" button to request permission/start browser sound output. Must still handle plain-HTTP secure-context blocking plainly; do not claim permission prompt will appear if browser forbids it on http://192.168.155.1:7411.
38. Browser audio route decision (Kramer, 14 Dec 2026): try the default-browser-audio design without HTTPS, helper, or unit-stream changes first in the next build. Keep plain HTTP address, ask permission on first open, Routing page says Browser output if granted otherwise Use browser button, and report the actual browser result honestly before choosing a bigger route.
39. SHIFT lock position correction (Kramer, 14 Dec 2026): lock icon is a clickable button connected to the left of the SHIFT button in the new Mirror layout, not on top of the SHIFT button. This supersedes item 28 position only.
40. SHIFT/lock combined button (Kramer, 14 Dec 2026): make lock and SHIFT one button with two clickable areas divided by a vertical bar. Left area is lock icon toggle; right area is SHIFT press/hold. Supersedes separate connected-button wording in item 39.
41. Combined lock/SHIFT button proportions: lock side occupies 1/3 of total button width; SHIFT side occupies 2/3, divided by vertical bar.

## Built 14 Dec 2026 — 0.13.0-next-build-list, not installed

Kramer said “go ahead and build”. Built in VM only; no install, no PC/MPC contact, no GitHub push.

1. Animated boot logo: locked lower-third GIF extracted to 26 pinned 320x240 frames in `mod/assets/splash-frames/`; supervisor sequences them detached through the stock splash socket on first boot only, with a four-second total budget and final-static-frame fallback. It does not block supervisor, helper, MAC pinning, or stock launch. Hardware must still prove frame replacement, timing, no overlay over stock, and clean stock arrival.
2. Companion logos/icons regenerated from the final static frame, including sidebar, favicons, and touch icon.
3. Bounded knobs use 7:00 minimum, 12:00 centre, 5:00 maximum. Mirror encoder is endless with no arc and relative steps.
4. Mirror page is an MPC Sample front-panel outline with screen, B1-B3, K1-K3, encoder, fader, pads, transport, SAMPLE, SEQ, SHIFT, PAD FX, KNOB FX, and MUTE in device-style positions.
5. SHIFT is one combined button: lock occupies the left one third, vertical divider, SHIFT occupies the right two thirds. Lock toggles held combinations; touch hold SHIFT plus second-finger tap works with scroll/zoom stealing prevented; locked controls use a lighter shade and original labels with no SHIFT+ prefix.
6. Separate Double STOP button removed. Double-pressing STOP itself sends synthetic double STOP silence.
7. Browser audio trial: separate monitor section removed, browser audio is default, permission is requested on first companion open, Routing says Browser output when granted and otherwise shows Use browser with an honest blocked/unavailable message. No HTTPS, helper, or unit-stream change was made.
8. Proven mirror auto-login/tile handling, SHIFT combinations, double STOP, MAC pinning, and inactive double-gated decoy protection were preserved.
9. Tests: companion production build passed; MCP test passed; host tests passed with 349 checks and 0 failures; supervisor and helper-capture tests passed, including animated splash sequencing.
10. Package: `~/workspace/wingman-qol-card.zip`, 53 entries, 4,520,132 bytes, SHA-256 `dbe1f04336b81454ec49497b92c0f497b28214ab2d7e38afcec8ff26cd5d381f`. All 35 package pins verified in staging.
11. Reference-mod deviations: animated frame sequencing extends the static splash method and needs hardware proof; Akai Remote Screen auto-login remains the previously approved deviation; browser audio is companion-only and not a Reference-mod method. Standalone impact: boot presentation and companion layout/audio only; standalone MPC workflow is unchanged, and Audinaut remains the low-latency route.
12. Hardware checks after a separately authorised install: animated logo timing and stock arrival; final-frame logos; knob endpoints/centre; Mirror layout positions; lock proportions and lighter shade; touch SHIFT hold plus SEQ/SAMPLE; double-press STOP silence; browser permission result and Browser output/Use browser wording; mirror still live; MAC pinning still clean; decoy protection still inactive.
42. Installed 14 Dec 2026: Kramer said "go ahead, install 0.13.0-next-build-list". Package hash verified in VM, on PC and on unit; 35/35 pins verified in staging and on card; recoverable backup WingmanQOL/backups/pre-0.13.0-next-build-list-20261214-093440 (16.0M); settings.conf and supervisor.conf preserved hash-identical (MAC pinning on, helper/surface armed, WINGMAN_STOCKTEMP=1 decoy inactive); 26 splash frames deployed; companion HTTP 200 pre-reboot (running process still 0.12.2 until reboot); no GitHub push, no reboot by agent. Hardware checks pending: animated logo at boot, real project no error, mirror live, browser permission result, Mirror layout/lock/touch, double-press STOP.

## Next build after 0.13.0 — logged only

1. Power-button prompt Reboot option (Kramer, 14 Dec 2026, corrected): “when the power button is pressed while powered on, stock will ask if you want to shutdown yes (b1) no (b3), add a Reboot (b2)”. In the next build, keep stock shutdown prompt behaviour and add a third option: B1 = Yes shutdown, B2 = Reboot, B3 = No. Logged only; do not build or install until Kramer says “go ahead” for the exact next build. Before building, establish how the stock power prompt can be intercepted or extended safely, preserve project/save safety, and flag any Reference-mod deviation or standalone impact in the build report.
2. Inspector stale mirror after shutdown (Kramer, 14 Dec 2026): “note for next build: when mpc is shutdown, inpector still showing screen” [sic]. Screenshot showed main Mirror state idle while inspector still displayed the last MPC screen. In the next build, clear or replace the inspector mirror with an honest disconnected/shutdown placeholder when the unit is shut down, mirror is idle/disconnected, or frames stop; do not leave the last frame looking live. Apply the same stale-frame rule to main Mirror and expanded mirror. Logged only; do not build or install until Kramer says “go ahead” for the exact next build.
3. 0.13.0 boot logo hardware result (Kramer, 14 Dec 2026): “answered yes, no boot logo. goes immediately to stock pad a01 screen”. Animated boot logo did not show on reboot; stock arrived cleanly at pad A01. Treat animated splash as failed/unproven on hardware. Next build must diagnose splash timing/socket/frame sequencing before claiming it works; do not delay or risk stock launch. Logged only; do not build or install until Kramer says “go ahead” for the exact next build.
4. 0.13.0 Mirror hardware result (Kramer, 14 Dec 2026): “yes i can see the mirror, the panel looks somewhat close, but with differences.” Live mirror is proven in the new front-panel layout; exact layout differences still need Kramer’s list before any layout correction build. Logged only; do not build or install until Kramer says “go ahead” for the exact next build.
5. Mirror layout reference (Kramer, 14 Dec 2026): “Use this as the reference for the layout. Also include the text above and below buttons and pads”. Reference photo saved as `assets/mpc-sample-front-panel-reference.jpg`. Next Mirror layout must follow the real MPC Sample front panel from that photo, including printed text above and below buttons and pads, not only control names inside buttons. Visible layout to reproduce: top strip with AKAI professional left, MAIN VOLUME knob, E F G H over A B C D bank letters, B1-B3 above screen, screen centre, MPC SAMPLE text and speaker grill right; MODE section left with SAMPLE/INPUT CONFIG, SEQ/STEP EDIT, PAD FX/FLEX BEAT, KNOB FX/FX SELECT, SHIFT, PAD BANK; K1 K2 K3 large knobs above pads; PAD PLAY section right with CHOP/NOTE ON, MUTE/UNMUTE ALL, LOOP/REVERSE, 16 LEVELS/TYPE, SAMPLE SELECT/SAVE SAMPLE, TAP TEMPO/METRO; fader left of pads; ERASE/COPY and NOTE REPEAT/TRIPLET bottom-left; encoder right of pads with microphone mark; minus/UNDO, plus/REDO, SAMPLE RECORD/RECALL, SEQ RECORD/RECALL, STOP, PLAY/CONTINUE bottom-right; pad labels below pads: 13 TRIM SAMPLE, 14 TIME CORRECT, 15 WARP, 16 PROJECT, 9 FADER, 10 REC QUANTIZE, 11 RESAMPLE, 12 SONG, 5 COMPRESSOR, 6 HALF SPEED, 7 DOUBLE SPEED, 8 MIDI CONFIG, 1 FULL LEVEL, 2 HALF SEQ, 3 DOUBLE SEQ, 4 COUNT-IN. Keep measured controls functional; any newly drawn but unmeasured controls must not be presented as applied/working until measured and hardware-proven. Logged only; do not build or install until Kramer says “go ahead” for the exact next build.
6. Layout reference rule (Kramer, 14 Dec 2026): “anything not clear, do not guess, ask me”. For the Mirror front-panel layout, if any label, position, colour, or control function is unclear from the reference photo, stop and ask Kramer instead of guessing.
7. Mirror update stall during K1 trim (Kramer, 14 Dec 2026): “when using k1 to move the start marker, it works for a few seconds, the become stuck for afew secs before it updates to the actual position on the device screen” [sic]. Screenshot showed main Mirror at 6% Start and inspector Mirror at 4% Start for A01 L.Dre - Fav Kick 3001, so main and inspector frames were also out of step. Next build must diagnose mirror frame pacing/queueing during continuous K1 movement, avoid stale-frame backlog, keep main and inspector in step, and measure update delay; do not claim smooth mirror until hardware-proven. Logged only; do not build or install until Kramer says “go ahead” for the exact next build.
8. Mirror mockup decisions (Kramer, 14 Dec 2026): B1/B2/B3 labels stay and are placed on the buttons; combined lock/SHIFT button remains; MAIN VOLUME is decoration only; A-H bank letters change according to the bank chosen; remove the added ENCODER word; fader stays unlabelled; mockup colours are fine; adapt proportions if possible, bearing in mind it might be used on a handphone screen.
9. Mirror mockup locked (Kramer, 14 Dec 2026): “ok lock this in for the next build”. The approved mockup is the React + Vite + TypeScript + Zustand front-panel mockup in companion/src/mockup/ and single-file preview ~/workspace/your_files/wingmanqol-mirror-front-panel-mockup-v2.html. Next build must translate that component/CSS into production Mirror, replacing static screen/status with live mirror, honest disconnected/shutdown placeholder, measured-control wiring, SHIFT lock/touch behaviour, bank-letter state, and responsive handphone layout; unmeasured controls stay visual-only/not claimed working until measured and hardware-proven.
10. Disconnected mirror display (Kramer, 14 Dec 2026): “for disconnected, show it as overlay over a blank screen, so it won't disrupt the ui”. In production Mirror and inspector mirror, disconnected/shutdown/idle/frame-stop state must keep the same screen size and front-panel layout, show a blank screen area, and place the disconnected message as an overlay on that blank screen; do not resize, collapse, or shift the UI, and do not leave the last live frame looking current.
11. Mirror scaling (Kramer, 14 Dec 2026): “can it scale everything according to the window width and height?” Production Mirror front panel must scale as one unit to fit available companion width and height, preserving layout proportions and label positions; disconnected overlay stays inside the same scaled screen area. Handphone behaviour must be checked so controls remain usable and text remains readable; if exact whole-panel fit makes touch targets/text too small, ask Kramer before choosing scroll/stacked compromise.
12. Knob indicator resize bug (Kramer, 14 Dec 2026): “slight bug, no need to update the ui, just include in next build, the indicator line on the knobs don't follow the knobs when resized”. Screenshot showed MAIN VOLUME and K1-K3 indicator lines offset from knob centres after resize. Next build must make knob pointer length/origin scale with knob size (percentage/SVG/viewBox based, not fixed pixel transform-origin), and check at desktop, narrow, and handphone sizes. Do not update mockup UI now.
13. Encoder indicator (Kramer, 14 Dec 2026): “the encoder should not have an indicator line, for next build only”. Production Mirror encoder is endless: no indicator line, no bounded arc, continuous wrap/relative steps. Bounded knobs keep indicator lines and 7:00/12:00/5:00 geometry. Do not update mockup UI now.
14. 0.13.0 SHIFT proof (Kramer, 14 Dec 2026): “shift and shift lock is working”. SHIFT and SHIFT lock in the 0.13.0 combined lock/SHIFT layout are hardware-proven by Kramer’s report.
15. Browser-audio trial result (Kramer, 14 Dec 2026): Routing shows **Use browser** and text “Browser blocked audio-input permission on this plain HTTP address, so Browser output is not active.” Kramer added: “it did not prompt for permssion when first loaded the page” [sic]. Plain-HTTP trial therefore failed to prompt/activate browser output; do not claim Browser output active. Next route decision remains HTTPS capture, computer helper, unit stream, or manual browser secure-origin setting, only after Kramer chooses.
16. Browser-audio HTTPS decision (Kramer, 14 Dec 2026): “use https for next build”. Next build must serve companion over HTTPS so browser can prompt for audio-input permission on first open and Routing can show **Browser output** when granted, otherwise **Use browser**. Flag plainly: self-signed/local certificate may cause browser warning unless trusted; browser audio remains companion-only with tens of milliseconds latency, Audinaut remains low-latency route; Reference-mod deviation/standalone impact must be stated in build report. Logged only until Kramer says “go ahead” for exact next build.
17. Sidebar logo (Kramer, 14 Dec 2026): “add to next build: change the logo to plain logo with wings and without the text, it is already added below it”. Companion sidebar top logo must be plain winged mark without WingmanQOL text inside the image, because the WingmanQOL wordmark already appears below it in the sidebar. Logged only; do not build until Kramer says “go ahead” for exact next build.
18. Inspector encoder and bounded-knob proof (Kramer, 14 Dec 2026): bounded knobs check answered “yes”, but “the encoder is not a know in the inspector” [sic, knob]. Screenshot showed inspector K1/K2/K3/FADER as knobs, with encoder still as Enc − / Push / Enc + buttons below. Next build must render inspector encoder as an endless knob with push, no indicator line and no bounded arc, consistent with item 13; bounded K1-K3 geometry 7:00/12:00/5:00 is confirmed.
19. Touchscreen tests deferred (Kramer, 14 Dec 2026): “i am not using a phone. leave all touchscreen test as a final step before going public”. Do not ask Kramer to run phone/touchscreen tests during normal builds; keep touch SHIFT hold+tap and handphone layout checks as final pre-public steps only.
20. 0.13.0 double-press STOP proof (Kramer, 14 Dec 2026): “yes it works”. Double-pressing STOP itself in the 0.13.0 Mirror layout stops a long sample; no separate Double STOP button needed.
21. Version scheme (Kramer, 14 Dec 2026): “change the version to 0.[phase num].[build num]”. From next build, WingmanQOL version format is 0.<phase number>.<build number>. Current phase number and starting build number must be confirmed by Kramer before naming the next build; do not guess.
22. Next version number (Kramer, 14 Dec 2026): “continue from the refinement builds, so next build is 0.3.14”. Current phase is Phase 3; refinement build count continues from 0.13.0, so next build version is 0.3.14.
23. 0.3.14 hardware fault (14 Dec 2026): Yes boot, shutdown attempt, blank screen, stuck WingmanQOL logo. Diagnosis: animated logo frames_sent=1/26 then static fallback; original stock alive; second autorun/supervisor started from inside original stock, launched duplicate stock crashing rc=134 loop, plain fallback also crashing, splash resent each cycle. Duplicate supervisor stopped over SSH on Kramer go-ahead, unit then powered off, Kramer confirmed “off”. Next build must prevent duplicate supervisor/autorun launch while stock/supervisor already running, handle shutdown cleanly, and fix animated logo frame sequencing. Do not answer Yes again until fixed or Kramer directs otherwise.

## Built 14 Dec 2026 — 0.3.15 fix-only, not installed

Kramer said “go ahead and build 0.3.15”. VM only; no install, PC/MPC contact, or GitHub push. Duplicate autorun/supervisor atomic /run lock guard, systemd-run active-unit no-fallthrough, refuse duplicate stock launch/restart, shutdown TERM/INT + systemd stopping checks prevent relaunch/splash, animated splash one bounded retry per frame with frame/rc logging and static fallback. Tests: companion build, MCP 84 tools, host 416 checks, supervisor 160 checks, helper capture passed. Package ~/workspace/wingman-qol-card.zip 53 entries, 2,687,719 bytes, SHA-256 91ec3ac2e2c11fa13172f97259a9eade7c959ca8f0392d0bf3fcc9574c421c37, 35/35 pins verified staging. Hardware-unproven: Yes boot, shutdown clean, duplicate guard on unit, animated logo frames, HTTPS/browser audio, K1 mirror.

## Built 14 Dec 2026 — 0.3.16 layout/splash fix, not installed

VM only; no install, PC/MPC contact, commit, or GitHub push. Hardware evidence addressed: new card layout is autorun.sh at root + autorun/WingmanQOL/; 0.3.15 service launched with card root only, companion 404 HTTP+HTTPS, stray root WingmanQOL/logs+tls created; duplicate guard proven (second autorun refused); splash frame00 ok, frame01+retry+static fallback rc1, 1/26 frames, stderr discarded, --drop --wait every frame.

- Explicit mod dir everywhere: PathGuard/ServiceConfig carry cardRoot + modDir; supervisor passes WINGMAN_MOD_DIR (arg + env) to service and stock/helper env; companion/settings/TLS/logs/MCP-PC/snapshots/sidecars/write guard resolve under the actual mod dir in both layouts. Sidecar .wmqol under card root still allowed; stray root WingmanQOL is not writable when the mod is autorun/WingmanQOL.
- Layout detection in autorun.sh + supervisor fallback: complete layout wins (companion/index.html, settings.conf, mod-pins.conf, wingman-service, scripts/); stray root logs/tls never shadows complete autorun layout; both complete = root layout wins, documented. Stray is logged, never auto-moved/deleted; manual migration plan in docs/INSTALL.md.
- Duplicate guard kept. No repo evidence proves safe second-prompt suppression or autorun.sh renaming/hiding, so neither is done; Yes first, No second documented in README/INSTALL and logged by autorun.
- Splash: --keep --wait for animated frames, final frame/static fallback --drop --wait releases ownership; stdout+stderr captured per call, sanitized first line + rc + frame logged; pacing between frames, bounded budget, one bounded retry, static fallback, frames_sent/total + first/last rc + elapsed logged.
- Mirror/HTTPS/SHIFT/double STOP/MAC pinning preserved; decoy protection remains inactive/doubly gated.
- Tests: companion build passed; MCP test passed (84 tools); host 444 checks, 0 failures; supervisor 177 checks passed; helper capture passed; aarch64 cross build passed (zig, glibc 2.31 target). Package ~/workspace/wingman-qol-card.zip, 53 entries, 4,733,322 bytes, SHA-256 eaa4bfc5c01c6097af51ae63df166e7af48efae0e71ae11ba6313f26bbdcd863, 35/35 pins verified in staging.
- Hardware-unproven: Yes boot on autorun layout, companion HTTP+HTTPS load, animated splash frames beyond frame00, clean shutdown, Mirror/K1, browser audio permission. Install cue: Kramer says "go ahead, install 0.3.16".
24. Mirror front-panel layout change (Kramer, 14 Dec 2026, screenshot): “remove the volume knob, enlarge the screen and align the center of the screen to the center of k2 knob. also align the row of b1-b3 buttons with the screen”. Logged only for next build; MAIN VOLUME decoration removed, screen larger, screen centre aligned to K2 centre, B1-B3 row aligned with screen. Do not build until go-ahead.
25. Mirror B1-B3 alignment clarified (Kramer, 14 Dec 2026): “yes, they should align so that they appear on top of the text menu in the screen”. B1-B3 row same width as enlarged screen, B1 left edge to screen left, B3 right edge to screen right, buttons appearing above the screen text-menu columns.
26. Browser audio input default (Kramer, 14 Dec 2026): “can it default to the mpc sample?” HTTPS prompt appeared but dropdown defaulted to Scarlett 2i2 microphone. Next build: after permission, enumerate audio inputs and auto-select MPC Sample input by label/device match, remember choice, never silently use Scarlett mic; if MPC input not found or ambiguous, show Use browser/manual choice honestly. Logged only.
27. Browser audio start fault (Kramer screenshot, 14 Dec 2026): Routing shows Use browser, “Browser output could not start: Could not start audio source”. HTTPS prompt appeared, dropdown initially Scarlett 2i2. Next build must auto-select MPC Sample, show exact selected input and exact browser error name/message, handle device busy/sample-rate/channel constraints honestly, never claim Browser output active on failure.
28. Browser audio MPC-selected failure confirmed (Kramer, 14 Dec 2026): he selected MPC Sample input, Routing still “Could not start audio source”. Investigate Audinaut/other app holding MPC USB input, 18-channel endpoint constraints, sample rate, exact getUserMedia error. Do not blame permission; prompt and selection worked.
29. Browser audio holder ruled out (Kramer, 14 Dec 2026): “audinaut not running, still cannot use browser”. MPC Sample selected, HTTPS prompt worked, Could not start audio source persists. Next build investigate browser constraints vs MPC multi-channel USB endpoint, exact error, fallback constraint ladder, auto-default MPC, selected-input display.
30. Sidebar logo fault (Kramer screenshot, 14 Dec 2026): “also the logo is using the old one”. Sidebar still shows old MPC+wing logo with WingmanQOL text below, not plain winged mark without text. Next build replace sidebar logo asset/cache-bust, verify no text inside image, wordmark below only.
31. Sidebar logo clarified (Kramer, 14 Dec 2026): “should be the logo with 2 wings and no text”. Use final-frame two-wing logo mark, no WingmanQOL text inside image; sidebar wordmark below remains separate text.
32. All app icons (Kramer, 15 Dec 2026): “same for all the icons in the app.” Favicon, touch icon, sidebar, companion logos/icons all use two-wings no-text mark, cache-busted, no old MPC+single-wing/text logo anywhere.
33. Mirror/inspector controls (Kramer screenshot, 15 Dec 2026): “1 & 2 are ok, but align encoder with the other knobs. also make the fader a vertical slider but don't extend the height of the row”. K1 mirror smoothness and disconnected/shutdown overlay accepted OK. Inspector encoder centre aligned with K1/K2/K3/FADER row centres; fader becomes vertical slider within same row height, no taller row.
34. 0.3.16 hardware tests closed (Kramer, 15 Dec 2026): “1 & 2 are ok” then “3 & 4 are ok” for remaining-test list — Mirror layout check, K1 mirror smoothness, disconnected overlay, clean shutdown all OK. Remaining known fails for 0.3.17: animated logo static 1/26, double autorun prompt, browser output start, old sidebar/app icons, encoder alignment + vertical fader same row height, Mirror layout remove volume/enlarge screen/K2 centre/B1-B3 menu alignment.

## Built 15 Dec 2026 — 0.3.17, not installed

Kramer said “go ahead and build 0.3.17”. VM only; no install, PC/MPC contact, commit, or GitHub push. Mirror: MAIN VOLUME removed, screen enlarged 400x300 to 480x360 design px, screen centre = K2 centre = 590px by construction, B1-B3 span full screen width above text-menu columns, whole-panel scaling + disconnected blank overlay preserved. Inspector encoder centre aligned with K1/K2/K3; fader vertical slider inside same label+44px row height. Browser audio: permission probe stopped immediately and never played, MPC Sample auto-default by label with remembered choice, Scarlett mic never silently used or connected, exact selected input + exact error name/message per attempt, constraint ladder exact/ideal-2ch/ideal-44100 -> exact plain -> preferred -> verified plain, device-busy honest, Browser output only after verified MPC track playing. Icons: sidebar/favicon/touch/all app icons regenerated two-wings no-text from splash frame-10, cache-busted ?v=0.3.17 + Vite hash, wordmark below sidebar only. Splash: full bounded 2000-char stdout/stderr logged per call, bounded delay-wait/keep-nowait/drop-wait probe ladder inside budget, static fallback, stock never depends on splash. Double prompt: guard kept, no proven suppression in repo, autorun.sh not renamed/hidden, Yes first No second. Stray root: tools/stray-root-cleanup.sh dry-run default, install-time only, refuses unless autorun layout complete and stray only logs/tls, preserves stray whole under backups/ never mixing cert/key; tests/mod/test_stray_cleanup.sh passed. Power B2 Reboot blocked/logged, not faked. Mirror auto-login, SHIFT lock, double-press STOP, MAC pinning, armed-settings handling, decoy inactive doubly gated preserved. Tests: companion build passed, MCP 84 tools passed, host 444 checks 0 failures, supervisor 177 checks passed, helper capture passed, stray cleanup passed, ARM64 zig glibc2.31 cross build passed. Package ~/workspace/wingman-qol-card.zip 53 entries, 4,729,989 bytes, SHA-256 e522d04b87acd08d2bc730ccd3846a148dabeb85d3cb93755e219ee861fe4075, 35/35 pins verified staging. Hardware-unproven: Mirror geometry on screen, inspector alignment/fader feel, Browser output start/sound, icons after cache, animated splash frames beyond 1/26, double prompt behaviour, stray cleanup on card. Install cue: Kramer says “go ahead, install 0.3.17”.
35. 0.3.17 hardware result (Kramer, 15 Dec 2026): “logo animated. why still 2 prompts?” Animated boot logo now works on hardware. Double autorun prompt remains; investigate safe suppression in next build, duplicate guard kept, Yes first No second meanwhile.
36. Double prompt rule (Kramer, 15 Dec 2026): “should not rename or hide autorun.sh, it will cause problems if the device is not properly shutdown, or a crash occurs”. Never rename/hide/move autorun.sh for prompt suppression. Investigate only helper/stock-launch prompt handling that leaves card entry intact after improper shutdown/crash.
37. Ask-once evidence (15 Dec 2026): the relaunched stock autorun question can be skipped in-process; scripts do not rename/hide autorun.sh. WingmanQOL next build: independent ask-once helper route, autorun.sh intact, duplicate guard kept, flag reference deviation/standalone impact.
38. 0.3.17 browser audio hardware result (Kramer screenshot, 15 Dec 2026): Selected input Microphone (MPC Sample Audio) (09e8:205c) correct, all constraint ladder attempts NotReadableError: Could not start audio source. Browser getUserMedia route cannot open MPC endpoint on his PC; next route decision native helper/Audinaut bridge or unit stream, do not keep guessing constraints.
39. Browser audio hold (Kramer, 15 Dec 2026): “hold this. I encountered similar problem in audinaut when I try to route the mpc sample mic, it says device is in use and held by another app. this could be the same issue here”. Hold browser-audio route decision; investigate MPC Sample mic endpoint held by another app, same holder as Audinaut device-in-use fault, before native helper/unit stream.
40. Mirror pad bank indicator fault (Kramer screenshot, 15 Dec 2026): “3 is ok, but the pad bank indicator is wrong. refer to the photo i attach earlier, the layout is shown there”. Mirror layout test 3 OK otherwise; fix pad bank indicator to match assets/mpc-sample-front-panel-reference.jpg exactly, do not guess unclear layout.
41. 0.3.17 tests 1 and 2 OK (Kramer, 15 Dec 2026): boot/stock A01 and companion HTTP/HTTPS/icons OK. Remaining: inspector controls test 4, browser audio held test 5, shutdown safety test 6, pad bank indicator fix.
42. 0.3.17 test 4 OK (Kramer, 15 Dec 2026): inspector encoder alignment, vertical fader same row height, K1 smoothness OK. Remaining test 6 shutdown safety; browser audio held; pad bank indicator + ask-once next build.
43. Browser audio fix 1 chosen (Kramer, 15 Dec 2026): “we try fix 1”. Investigate USB gadget capture channel count 18ch -> stereo/highest Windows-accepted, report 16 USB outputs trade-off before any build. WASAPI probe proved GetMixFormat AUDCLNT_E_UNSUPPORTED_FORMAT, holder ruled out.
44. Browser audio FIXED 15 Dec 2026: root cause stale Windows 18ch endpoint cache, unit stereo. Route ii uninstall MPC Sample Audio no driver delete rebuilt stereo, WASAPI GetMixFormat/shared Initialize success, Kramer screenshot Browser output exact MPC 2ch 44100 latency ~10ms. Audible Scarlett + Audinaut test pending Kramer.
45. Kramer 15 Dec 2026: “yes all working” after Browser output + Audinaut test prompt. Browser audio and Audinaut MPC Sample route hardware-proven. Remaining 0.3.17 test 6 shutdown safety unless reported. Next build logged ask-once + pad bank indicator, no build without go ahead exact version.
46. Future enhancement logged (Kramer, 15 Dec 2026): “add for future enhancement, implement another option in routing, using the share audio from remote screen”. Add Routing option using Akai Remote Screen Share Audio as alternative to Browser output/Audinaut. Investigate protocol audio messages, permission, latency/CPU, view-only safety, standalone impact, Reference-mod deviation before build. Log only, no build without go ahead exact version.
47. Share Audio rationale (Kramer, 15 Dec 2026): “i think the latency would be better, since akai build it together with the remote screen to reduce latency”. Treat as hypothesis to measure vs Browser output ~10ms reported + USB/capture buffering and Audinaut low-latency route; do not claim until measured same project/sequence.
48. 0.3.17 test 6 shutdown safety PASS (Kramer, 15 Dec 2026: “yes pass”). 0.3.17 hardware tests complete: logo, boot/A01, companion/icons, Mirror except pad bank indicator, inspector/K1, Browser output, Audinaut, shutdown/disconnected/next boot. Next build logged ask-once, pad bank indicator, Share Audio future enhancement. No build without go ahead exact version.
49. Shutdown prompt labels corrected by Kramer 15 Dec 2026: B1 No, B3 Yes. Earlier B1 Yes/B3 No assumption wrong. Prompt appears MPC + Mirror. Reboot B2 capture in progress.
50. Shutdown prompt capture hardware-proven 15 Dec 2026: B1 No B3 Yes, prompt MPC+Mirror, helper saw B2 press/release during prompt, stock ignored B2 visibly/no LED burst/no Mirror frame, B1 returned A01+Mirror, supervisor quiet. LED-off/restore bursts inferred prompt signatures, combine evidence for detection. Reboot B2 design record B2 only prompt-certain, require B3 Yes, convert final poweroff only. Log only no build without go ahead exact version.
51. Kramer 15 Dec 2026: “add reboot to the next build”. Reboot B2 included in next build scope with ask-once + pad bank indicator unless he narrows scope. Log only, build only on “go ahead and build” exact version.

## Built 15 Dec 2026 — 0.3.18, VM only, not installed

Kramer said “go ahead and build”. Scope: ask-once, pad bank indicator, Reboot B2. Ask-once independent in-process: only relaunched stock helper process told exact card-root autorun.sh does not exist (open/stat/access ENOENT), file untouched, duplicate guard kept, helper.ask_once absent/true on false/invalid off, fingerprint gated. Pad bank: EFGH/ABCD compact shared 4-column grid, active white lit, inactive dim, green pill under active column, local bank letters change, PAD BANK visual-only no device claim. Reboot B2: B1 No B3 Yes, combined LED-off burst + B2 no-repaint + B3 evidence, B1/other activity clears, B3 alone shutdown, normal B2 untouched, only final poweroff exec/system converted to reboot, helper.reboot_b2 absent/true on false/invalid off, fingerprint gated, transitions logged. Tests: companion build passed, MCP 84 tools passed, host 499 checks 0 failures, supervisor passed, helper capture passed, stray cleanup passed, ARM64 zig glibc2.31 cross build passed. Staging /tmp/wingman-0318-stage pins 35/35 verified. Package zip creation blocked by execution-risk safeguard notice on build output; needs explicit approval to copy staging into ~/workspace/wingman-qol-card.zip and report hash/size/entries. Hardware-unproven: ask-once second prompt skip, bank indicator visual, Reboot B2 prompt detection/final conversion/normal B2/shutdown/B1 cancel. No install, PC/MPC contact, commit, GitHub push.
52. 0.3.18 packaged+installed 15 Dec 2026 (Kramer: "Begin copy and go ahead and install"). Staging /tmp lost, re-created from 0.3.18 build artifacts via package-card.sh, 53 files, pins 35/35 staging+card. Zip ~/workspace/wingman-qol-card.zip 2,818,469 bytes SHA256 94b731dc16fb2420258b077fa59728c9a97fd6f6afc19bf6c496d67ee0fb1a55, hash matched VM/PC/unit. Backup autorun/WingmanQOL/backups/pre-0.3.18-20261214-190904 9.0M, settings/supervisor hash-identical, logs/tls/user folders preserved, armed, MAC on, decoy inactive, HTTP/HTTPS 200, running process 0.3.17 until Kramer reboots. No GitHub push. Hardware tests pending: ask-once, pad bank, Reboot B2 order.
52. SHIFT lock fault reported Kramer 15 Dec 2026: “the lock shift does not behave like the actual holding of shift key”. Investigate companion lock vs physical SHIFT held semantics, exact example pending Kramer. Log only no build without go ahead.
53. SHIFT lock exact fault Kramer 15 Dec 2026 screenshot A04 Sample 001: physical SHIFT changes B1 Loop Lock B2 Normalize B3 Flatten, companion SHIFT lock or holding companion SHIFT does not. Need true held SHIFT state sent to unit while lock/hold active, screen B labels update, release order. Investigate code/logs, log only no build without go ahead.
54. 0.3.18 ask-once PASS Kramer 15 Dec 2026: “rebooted, and answered yes, no sceond prompt”. Remaining pad bank, normal B2, shutdown B2+B1 cancel, B3 alone shutdown, B2+B3 reboot, companion/mirror/browser.
55. 0.3.18 test 2a PASS Kramer 15 Dec 2026 companion HTTP/HTTPS Mirror pad bank indicator.
56. 0.3.18 test 2b PASS normal B2 Tune outside shutdown prompt.
57. 0.3.18 test 2c PASS power prompt B2 then B1 No cancels no reboot.
58. 0.3.18 test 2d PASS B3 Yes alone normal shutdown power off.
59. 0.3.18 test 2e PASS boot after shutdown Yes first no second A01.
60. 0.3.18 test 2f FAIL Kramer 15 Dec 2026 B2 then B3 shutdown not reboot. Diagnose logs prompt detection/arm/conversion.
61. Next build logged Kramer “log for now” 15 Dec 2026: Reboot B2 CC b0 LED parser fix measured-byte tests heartbeat b0 35 exclusion candidate counts conversion -w handling/logging. True held SHIFT separate unless added. No build without go ahead exact version.
62. Companion pad fault Kramer 15 Dec 2026: pressing pad in companion Sample mode plays sample but doesn't switch to that pad like physical pad. Investigate pad MIDI route vs surface pad select, stock settings. Log only.
63. Enhancement kept Kramer 15 Dec 2026 DFOS 0.4.0 item 2: PAD BANK + pad 1-8 chooses bank on every page. Assign WingmanQOL Phase 3 core workflow enhancement, after physical pad capture, synthetic surface pad, PAD BANK identity measurement, true held SHIFT/combination safety. Standalone-first if surface route proven, companion bank indicator must match device bank, no local-only claim. Black-box reference only, no DFOS code. Log only no build without go ahead exact version/scope.
64. Pad capture 15 Dec 2026 marker 825 lines: PAD1 ch10 note37 vel57, PAD5 note40 vel72, PAD13 note49 vel37, PAD16 note53 vel66; press 99 pressure a9 release 89 ch10, all empty screen selected. Notes non-arithmetic, capture remaining 12 before synthetic all-16. LED SysEx index pad-1.
65. Pad capture batch2 marker3384: PAD2 ch10 note36, PAD3 note42, PAD4 note82 sample, PAD6 note38. Fresh marker4198 lines.
66. Pad capture batch3 marker4198: PAD7 note46 PAD8 note44 PAD9 note48 PAD10 note47 PAD11 note45 ch10. Marker5189 final PAD12,14,15.
67. Pad capture complete all16 ch10: 1:37 2:36 3:42 4:82 5:40 6:38 7:46 8:44 9:48 10:47 11:45 12:43 13:49 14:55 15:51 16:53. Press99 pressure a9 release89. Combined build option recommended Reboot+SHIFT+pads, awaiting Kramer option/go ahead.
68. Built 15 Dec 2026 — 0.3.19 option1 combined, VM only, not installed. Kramer “option 1, go ahead and build”. Reboot B2 CC b0 LED parser, heartbeat b0 35 excluded, candidate counts, poweroff -w stripped to reboot, measured-byte tests. True held SHIFT down/up lease 2.5s heartbeat watchdog, repeated safe buttons/knobs/encoder/fader while held, SHIFT+PAD refused. Synthetic pads measured ch10 table, companion route replaces MIDI no double, channel-aware watchdog. Tests companion+mockup build, MCP pass, host 530 checks 0 failures, supervisor 187, helper capture, stray cleanup, ARM64 zig glibc2.31. Staging /tmp/wingman-0319-stage 53 files pins 35/35. Zip copy blocked by safeguard, needs explicit copy approval. No install/PC/MPC/push/commit. Hardware unproven all three fixes.
68. Mirror pads square Kramer 15 Dec 2026 screenshot rectangular pads: note for next build make pads square to represent actual pads. Preserve labels/layout scaling selected highlight. Log only, 0.3.19 already built not changed without go ahead.
69. 0.3.19 packaged+installed 15 Dec 2026 Kramer "Begin copy and go ahead and install 0.3.19". Zip ~/workspace/wingman-qol-card.zip 2,828,928 bytes SHA256 f8022a787d97ebcebf4db1dffd2092b589d6068b4f246ff69f8af6bd78d1309c 53 files 60 entries, hash matched VM/PC/unit, pins 35/35 staging+card. Card /media/51C6-C9AA 58.6G 10.2G free, backup autorun/WingmanQOL/backups/pre-0.3.19-20261215-043057 10.0M, settings/supervisor hash-identical, logs/tls/backups preserved, helper/surface armed, MAC on, decoy inactive, HTTP/HTTPS 200, API still 0.3.18 until Kramer reboots, transfer cleaned, no GitHub push. Square pads logged item68 next build.
69. 0.3.19 hardware Kramer 15 Dec 2026 tests2-4 failed, holding SHIFT or lock does not change screen. Diagnose companion commands service/helper logs lease synthetic SHIFT/pads. Clarify pad results.
70. Next build Kramer screenshot: add build version number to right of Companion in header. Log only.
71. 0.3.19 SHIFT lock test2 PASS after hard reload Kramer 15 Dec 2026. Pads pass.
72. 0.3.19 SHIFT hold/release PASS Kramer 15 Dec 2026.
73. 0.3.19 SHIFT disconnect watchdog PASS Kramer 15 Dec 2026 labels returned.
74. 0.3.19 Reboot steps1-5 PASS step6 FAIL B2+B3 shutdown instead reboot Kramer 15 Dec 2026. Diagnose logs after boot candidate/record/arm/convert.
75. Future expansion after all phases complete Kramer 15 Dec 2026: USB host mode MPC Sample. Stock device only, Melodee proof host MIDI/audio, trade-off computer USB network/audio/MIDI/file off, power, safe switch back. Not current phase/build.
76. Future enhancement Kramer 15 Dec 2026 Mirror direct SHIFT-function buttons instead of SHIFT+button, save extra SHIFT step. Dynamic page-specific labels/functions, measured identities, safe sequence true SHIFT down button up release or direct surface, no guessed functions, standalone unchanged. Log only not 0.3.20.
77. Future enhancement Kramer 15 Dec 2026 same direct SHIFT-function buttons in inspector mirror too, shared behaviour labels safety. Log only.
76. Built 15 Dec 2026 — 0.3.20, VM only, not installed. Kramer “go ahead and build”. Reboot evidence: transition/conversion lines fsynced immediately and bypass capture cap, B2/B3 press tags carry candidate state, near-miss many-off burst counts logged on press/tick. Mirror pads square (design height 1410, whole-panel scaling preserved) + mockup square. Companion header version right of Companion, stale tab warning on version mismatch, SHIFT status from confirmed service result, service logs every shift_hold action. Pads/SHIFT/ask-once/autorun.sh/MAC preserved, decoy inactive. Tests companion+mockup build, MCP 84 tools, host 535 checks 0 failures, supervisor 187, helper capture, stray cleanup, ARM64 zig glibc2.31. Staging /tmp/wingman-0320-stage 53 files pins 35/35. No install/PC/MPC/push/commit. Hardware unproven: reboot step6 evidence/conversion, square pad layout, stale warning, SHIFT confirmed status.
78. 0.3.20 packaged+installed 15 Dec 2026 Kramer "Begin copy and go ahead and install 0.3.20". Zip ~/workspace/wingman-qol-card.zip 2,752,235 bytes SHA256 b28dff2366fe9243b51896f832754f7869107c965629e60a70576bc9ebec89cf 53 files 60 entries, hash matched VM/PC/unit, pins 35/35 staging+card. Card /media/51C6-C9AA 58.6G 10.2G free, backup autorun/WingmanQOL/backups/pre-0.3.20-20261215-050307 10.1M, settings/supervisor hash-identical, logs/tls/backups/splash.marker preserved, helper/surface armed, MAC on, decoy inactive, HTTP/HTTPS 200, API still 0.3.19 until Kramer reboots, transfer cleaned, no GitHub push.
78. 0.3.20 screenshot Kramer 15 Dec 2026 header Companion 0.3.20 square pads Mirror A01 unit connected. Visual pass pending his words.
79. 0.3.20 square pads and header PASS Kramer 15 Dec 2026.
80. 0.3.20 companion pads and SHIFT lock/hold confirmed status PASS Kramer 15 Dec 2026.
81. 0.3.20 Reboot1-4 PASS step5 FAIL shutdown Kramer 15 Dec 2026. Read fsynced previous log after boot.
82. Kramer 15 Dec 2026 after ready device shutdown by itself. Await screen/power details, diagnose logs when boot.
83. Self shutdown screen A01 short while unattended Kramer 15 Dec 2026.
84. Plain stock No boot A01 stayed on 2min Kramer 15 Dec 2026. Self shutdown WingmanQOL path. Next Yes boot focused supervisor/last-exit read first minute, log retention several surface logs.
85. Isolation helper.reboot_b2=false Yes A01 stayed 2min Kramer 15 Dec 2026. Reboot path implicated self shutdown/reboot. Keep false until fix proven. Diagnose code startup candidate/arm/expiry/intercept.
86. Reboot B2 HOLD Kramer 15 Dec 2026: hold fix, move reboot feature till after all phases complete, disable all reboot code in meantime so future testing unaffected, keep settings helper.reboot_b2=false, full history docs/REBOOT-B2-HISTORY.md. Next authorised build must disable candidate/record/arm/conversion/parsing/tick/logging/flush/default-on; no code change/build until go ahead.
86. Kramer 15 Dec 2026 hold Reboot fix until after all phases, include code disable in next build so reboot code cannot affect future testing. Default off explicit true also disabled/ignored until post-phases resume. Record doc GitHub.
87. Built 15 Dec 2026 — 0.3.21, VM only, not installed. Kramer “go ahead and build”. Reboot B2 disabled in code: rebootB2Armed always false, supervisor mode disabled/env 0 any helper.reboot_b2 value, candidate/record/arm/conversion/parsing/tick/logging/fsync unreachable, stock prompt only. Pads/SHIFT/ask-once/square/header/stale/MAC preserved, decoy inactive. Tests companion+mockup, MCP 84, host 535/0, supervisor, helper capture, stray, ARM64. Staging /tmp/wingman-0321-stage 53 files pins 35/35. No install/PC/MPC/push/commit.
87. Kramer 15 Dec 2026 after 0.3.21 install interim push GitHub repo.
88. 0.3.21 installed 15 Dec 2026 (Kramer: "Begin copy and go ahead and install 0.3.21"). Zip 2,717,867 bytes SHA256 6763c93c0403d8778bb5460e5b0ed7422b0816a1286f61e2df71593ab69d2dd6 verified VM/unit, backup autorun/WingmanQOL/backups/pre-0.3.21-20261215-054544 10.3M, settings/supervisor hash-identical (helper.reboot_b2=false, helper/surface armed, MAC on, decoy inactive), logs/tls/backups preserved, pins 35/35 card, splash 26, HTTP/HTTPS 200, running process 0.3.20 until Kramer reboots. Hardware pending: Yes boot A01 five minutes no self-shutdown/reboot, pads, SHIFT, stock shutdown prompt.
88. 0.3.21 test1 PASS Kramer 15 Dec 2026 boot ask-once logo A01 header. Five-min watch pending report.
89. 0.3.21 five-min A01 watch PASS Kramer a01 stay 15 Dec 2026 reboot code disabled.
90. 0.3.21 companion pads and SHIFT lock/hold PASS Kramer both pass 15 Dec 2026.
91. 0.3.21 stock shutdown prompt PASS Kramer passed 15 Dec 2026 B2 Tune B2+B1 cancel B3 shutdown no reboot.
92. 0.3.22 tests1-2 PASS Kramer 15 Dec 2026 boot header pads SHIFT Mirror browser. Five-min watch pending.
93. 0.3.22 five-min A01 watch PASS Kramer a01 stayed 15 Dec 2026.
94. Kramer screenshot Phase3 items panel move section to new item left sidebar next build. Tracks page no longer carries panel. Name plain Phase 3 unless Kramer chooses.
95. 0.3.22 test3 Phase3 status panel PASS Kramer 15 Dec 2026.
96. 0.3.22 test4 page following PASS Kramer Sample screen shown Sequence screen shown. Rename Step Edit to Sequence next build.
97. Built 15 Dec 2026 — 0.3.23 items1-4 + Phase3 capture1-8, VM only not installed. Phase3 sidebar page, Tracks panel removed, Step Edit renamed Sequence. PAD BANK measured ch1 note35 synthetic hold lease/watchdog, 400ms settle, pads1-8 bank A-H, pads9-16 refused, pad releases before PAD BANK, device bank from stock TX LED CC57-64 to /tmp state + service snapshot/get_pad_bank. phase3_capture item1-8 markers with safe throwaway actions/evidence, no guessed identities; core groups remain honest model/partial until hardware capture/proof. Reboot B2 disabled. Tests companion build, MCP90, host555/0, supervisor, helper capture, stray, ARM64 zig glibc2.31. Staging /tmp/wingman-0323-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2755030 bytes SHA256 ef6071007d7c0bd08aca9ef6860387f9d70241c2d457a6dbe3beb74450eb7922 60 entries. No install/PC/MPC/push/commit.
97. Browser output on/off toggle Routing next build Kramer 15 Dec 2026. Off stops browser audio capture/output cleanly, on restarts selected MPC input, state honest.
98. Add confirmation for all Phase3 groups1-8 next build Kramer 15 Dec 2026. Automated where safe synthetic Mirror LED API project compare audio, manual only names lights ear conditional first throwaway. Honest pass fail unknown, no model-only claimed applied.
99. Built 15 Dec 2026 — 0.3.24 browser output toggle + confirmation all, VM only not installed. Includes 0.3.23 Phase3 sidebar/Sequence/PAD BANK/capture. Routing Browser output On/Off toggle remembered, off stops capture/output, on restarts selected MPC input, honest on/off/permission/failed. phase3_confirm item1-8 + phase3_confirm_all service/UI/MCP: automated synthetic/Mirror/LED/API/project/audio checks, manual names/lights/ear/conditional/throwaway prompts, pass/fail/unknown criteria, verdict unknown until evidence, model-only not applied. Reboot B2 disabled. Tests companion+mockup, MCP92, host558/0, supervisor, helper, stray, ARM64. Staging /tmp/wingman-0324-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2763136 bytes SHA256 f53806bee993b245087d9aa0bbca2770981feff8722c8b75c0bbbe8c074a4f15 60 entries. No install/PC/MPC/push/commit.
99. Fix companion bank indicator screen refresh lag next build. API 0.073s A-E, Kramer physical tap few seconds screen lag.
100. Built 15 Dec 2026 — 0.3.25 consolidated confirmation build, VM only not installed. Kramer “go ahead and build 0.3.25 with all confirmation items”; no piecemeal build, manual-first, documented stock/prior proof not retested. Fixes: companion bank indicator lightweight get_pad_bank poll 250ms + full state 1s (API truth was ~73ms, old 5s poll caused screen lag); append-only helper trigger queue consumed in order, rapid confirmation markers no longer overwrite, phase3_confirm_all queues all+item1-8 markers. Groups1-8 confirmation plans now carry knownDocumented, unknownClaim, confirmationRoute, manualFirst/doNotRetestDocumented; harness plans marker-only, knownNoRetest vs unknownClaims, consolidated rapid markers, bank lag polling, claim evidence required for pass. Existing model/partial routes unchanged and honest: group1 loop/fades/probability, group2 transforms, group3 Song truth/HLD/beyond16/convert, group4 mute-off/solo/pad/timing, group5 click routing/recording exclusion, group6 parameter map/range erase, group7 claimed popups/committed page/Note Repeat, group8 lag/physical timing/watchdog remain unknown until unit evidence. Deviations: synthetic PAD BANK, bank LED /tmp state, capture/confirmation markers, browser toggle companion-only, any future runtime loop/automation/transform/range/committed-page writes require confirmation. Standalone stock workflow unchanged by markers/plans/toggle; note/automation-writing routes would change standalone playback and stay throwaway/undo gated. Reboot B2 disabled, autorun.sh untouched, decoy inactive, MAC pinning preserved. Tests companion+mockup, MCP92, host559/0, supervisor, helper incl rapid markers, stray, harness18, ARM64 zig glibc2.31. Staging /tmp/wingman-0325-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 4939849 bytes SHA256 2caf7a9d732d78eae7dc4972ec54468d30d4b9798311f33f3665e9ccaf960401 60 entries. No install/PC/MPC/push/commit.
101. Built 15 Dec 2026 — 0.3.26 recommended Phase 3 scope, VM only not installed. Kramer "go ahead and build 0.3.26 with recommended Phase 3 scope". Included: group2 Strength/Humanize (timing/velocity/length)/Spread (tick/tune/slice) transforms with one-level snapshot undo_phase3; group6 automation range erase refuses unknown lane (param required), snapshot undo; group7 claimed-popup committed state Time Correct/Project Save/Sample Save only, unclaimed fail-closed unknown (helper polling hook hardware-unproven); group1 selection loop only, clear_selection_loop + loop clears on sequence switch. Deferred/excluded unchanged: fades/probability, direct Song/forced HLD, mute hook/copy, longer count-in/global/click injection, unclaimed popups, Reboot B2 disabled, decoy inactive, touchscreen final only. Honest limit: transforms/erase/loop/popup routes remain model-only applied:false until throwaway hardware proof (before/after/undo/save/reload, claimed popup open/close vs Mirror, loop wrap/clear/switch). Tests companion+mockup, MCP95, host567/0, supervisor, helper incl rapid markers, stray, harness18, ARM64 zig glibc2.31. Staging /tmp/wingman-0326-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2781730 bytes SHA256 f53c2ea6753b713d4f9030355eb94482deca65fd1d9d84da74093220c6365b17 53 entries. No install/PC/MPC/push/commit. Install cue separate: "go ahead and install 0.3.26".
102. Built 15 Dec 2026 — 0.3.27 helper popup-read route with version label fix, VM only not installed. Kramer "go ahead and build 0.3.27 helper popup-read route with version label fix". Group7: claimed-popup mapping Time Correct/Project Save/Sample Save only, unclaimed/stale/malformed unknown fail-closed, helper state-file route (/tmp/wingman-committed-popup, source helper-committed-popup, 3s freshness), get_committed_popup service/MCP, popupSource/popupRouteProven fields. Honest limit: no stock pointer route proven (no wrapper address or popup identity values), helper popupReadArmed stays false, route applied:false, following unknown until hardware proof vs Mirror. Version label fix: kModVersion/companion/supervisor splash+start/autorun/settings/package all 0.3.27, tools/check-version-labels.sh one-source gate runs in package-card.sh on staging (service binary + companion bundle + labels). Group2/6/1 model-only unchanged applied:false. Reboot B2 disabled, decoy inactive, autorun.sh untouched in repo template. Tests companion+mockup, MCP96, host569/0, supervisor, helper incl rapid markers, stray, harness18, ARM64 zig glibc2.31, version gate staging. Staging /tmp/wingman-0327-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2784073 bytes SHA256 1a2d45a68ed383fdcb5de13d5a9b79a2eef773d2f1d8c80bad9446d16f117f82 53 entries. No install/PC/MPC/push/commit. Install cue separate: "go ahead and install 0.3.27".
103. Built 16 Dec 2026 — 0.3.28 helper popup-read armed route, VM only not installed. Kramer "go ahead and build 0.3.28 helper popup-read armed route". Group7 armed: one call-site redirect captures stock screen-state object, trampoline restores argument registers and tail-calls original unchanged, helper thread polls committed popup read-only every 150ms, publishes claimed Time Correct/Project Save/Sample Save + none only, everything else unknown fail-closed, 1s republish inside 3s service freshness. Gates: helper.popup_read absent/true on, false/invalid off, exact fingerprint, expected capture-site instruction word, veneer/mprotect/icache failure disarms feature only, pointer alignment, popup/mode identity ranges, registry sanity, invalid streak clears capture. Deviation: helper first stock text patch, Reference-mod hook class (fixed offset, expected word, veneer, per-feature fail-closed), boot method unchanged, autorun.sh untouched in repo template, standalone/saved data unchanged. Honest limit: hardware following unproven, applied:false, popupRouteProven:false until Mirror+API agree per claimed popup open/cancel; Project/Sample Save safe open routes still unproven, do not guess. Group2/6/1 model-only unchanged. Reboot B2 disabled, decoy inactive. Version labels 0.3.28 one-source gate. Tests companion+mockup, MCP96, host578/0, supervisor, helper incl rapid markers, stray, harness18, ARM64 zig glibc2.31, trampoline bytes verified, version gate staging. Staging /tmp/wingman-0328-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2883765 bytes SHA256 47fde8864a0a533e1adf8b0388d03a2f655a8e853c62fae12201f03a1d4716ce 60 entries. No install/PC/MPC/push/commit. Install cue separate: "go ahead and install 0.3.28".
104. Built 16 Dec 2026 — 0.3.29 popup-read crash fix, VM only not installed. Kramer "go ahead and build 0.3.29 popup-read crash fix". Hardware evidence: 0.3.28 armed route crashed stock rc=139 twice at startup, plain-stock fallback caused double prompt; helper.popup_read=false isolation booted clean single prompt, helper/ask-once/synthetic survived. Exact faulting instruction unknown, route stays unproven. Fix: supervisor default OFF, explicit helper.popup_read=true only opts in for proof (absent/false/invalid off), settings example false; hardening per plausible crash class — process_vm_readv safe reads for site word and poll fields (stale pointer cannot segfault stock), patch window keeps text page executable (RWX, RW fallback) with redirect verify + original-word restore on failure, bti c landing pads on veneer/trampoline, trampoline normal call/return instead of tail branch into stock. Claimed popups only, everything else unknown fail-closed, applied:false, popupRouteProven:false until Mirror+API proof with explicit opt-in. Group2/6/1 model-only unchanged. Reboot B2 disabled, decoy inactive, autorun.sh untouched in repo template, standalone/saved data unchanged with default off. Tests companion+mockup, MCP96, host579/0, supervisor191 checks, helper capture, stray, harness18, ARM64 zig glibc2.31, trampoline bytes verified (bti c, blr, ret), version gate staging. Staging /tmp/wingman-0329-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2884631 bytes SHA256 4e0768e234a8acc433c03fe339228ca27da424dba87f5de9256c1fe7233c21a7 60 entries. No install/PC/MPC/push/commit. Install cue separate: "go ahead and install 0.3.29".
105. Built 16 Dec 2026 — 0.3.30 consolidated popup-read crash-evidence build, VM only not installed. Kramer "new consolidated build with the crash evidence" + "test crash in VM first". Evidence: 0.3.28 armed rc=139 twice, 0.3.29 opt-in proof boot rc=135 twice, popup_read=false isolation clean single prompt both builds, helper never published. VM crash simulation added to host tests: abstract execution reproduces 0.3.29 shape hazards (stack-arg shift from 96-byte frame held across indirect call into stock; indirect branch to a stock entry that may not be a BTI landing pad) and shows 0.3.30 shape removes both — simulation only, no ARM64 execution in VM (no qemu), not hardware proof, exact faulting instruction still unknown. Fix shape: trampoline records, restores argument registers, restores frame (SP/x30 exactly original), tail-exits via exit veneer (bti c; direct B to original target, encoded at install, range/alignment fail-closed); no indirect branch into stock, no stack shift. 0.3.29 safe reads + executable patch window kept. Default OFF/opt-in only unchanged, claimed popups only, everything else unknown fail-closed, applied:false, popupRouteProven:false. Group2/6/1 model-only unchanged. Reboot B2 disabled, decoy inactive, autorun.sh untouched in repo template, standalone/saved data unchanged with default off. Tests companion+mockup, MCP pass, host583/0 incl VM crash sim, supervisor191, helper capture, stray, harness18, ARM64 zig glibc2.31, trampoline bytes verified (bti c first, frame restore before br x16, zero blr x16 in helper), version gate staging. Staging /tmp/wingman-0330-stage 53 files pins35/35. Zip ~/workspace/wingman-qol-card.zip 2796544 bytes SHA256 3872e8edf659cfc33f5be8f4eb3a616fe803ec3483673f6ae8828cc0e2176e30 60 entries. No install/PC/MPC/push/commit/settings change. Install cue separate: "go ahead and install 0.3.30".
106. Built 16 Dec 2026 — 0.3.31 Gemini live screen/surface state and capture plan, merged into local main on Kramer go-ahead. Includes popup veneer literal fix 0x58000070 with decoded-target regression test, registry stride 0x28, overlay offset 0x110, helper screen-state and passive surface snapshot publishing, service 75ms helper-file sync/WebSocket broadcast, capture_buttons_plan for 11 unmeasured Ch1 notes plus CC19, companion Follow unit/live telemetry/Mirror LED-RGB-K1-K3-fader-SHIFT feedback, Shift+click Sequence fix. Always-on passive surface parsing approved by Kramer (leave it, no setting gate); Reboot B2 remains disabled. Popup-read remains default off/opt-in, claimed popups only, applied:false until hardware proof; mode/overlay/stride constants hardware-unproven. Metadata left alone per Kramer. Hardware proof pending after install/reboot: boot/helper survival, popup-read proof only on separate cue, live mode/popup/surface/Mirror, short 8-safe-button plus CC19 capture run, guarded ERASE/record only later if needed.
107. Captured 16 Dec 2026 on 0.3.31 hardware: MINUS Ch1 note55, PLUS54, CHOP75, LOOP74, 16 LEVELS40, SAMPLE SELECT36, NOTE REPEAT11, TAP TEMPO53, ERASE9, SAMPLE RECORD73, SEQ RECORD80, MAIN VOLUME CC19. Next build scope logged only: wire measured identities into Mirror/companion/MCP synthetic surface commands, update capture plan to complete, tests, version bump, push public after build. Popup-read proof separate cue. Kramer always throwaway project; remove microSD boots stock; no safeguard friction questions.
108. Built 16 Dec 2026 — 0.3.32 measured-button wiring + unknown-CC capture, Kramer go-ahead build + popup-read on + install. Wired MINUS55 PLUS54 CHOP75 LOOP74 16LEVELS40 SAMPLESELECT36 NOTEREPEAT11 TAP53 ERASE9 SAMPLEREC73 SEQREC80 MAINVOL CC19 into helper/service/Mirror/companion/MCP remote_tap/remote_control; capture plan complete, remaining routes REC GAIN unknown-CC/SHIFT+button/LED TX/popup-mode-overlay/synthetic proof. Generic unknown-CC snapshot (last CC/value/count) for REC GAIN. Popup-read turned on at install per Kramer; veneer fix hardware proof pending reboot. Reboot B2 disabled, metadata alone, push public after build.
109. Captured 16 Dec 2026 on 0.3.32 hardware, consolidated run (popup-read on, clean boot, no crash/fallback): REC GAIN no surface CC, analogue-only panel-wise (unknownCc stayed baseline, no CC RX during turn). Time Correct popup 0x3100 and Sample Save popup 0x30fc proven open and B1 close back to none 0x3080; Project Save popup unknown, not opened. Mode IDs pass: sample-mode 0x20a8, sequence-mode 0x20ac, file-load 0x20aa. Overlay capture is on (helper poll publishes overlay name/ID) but overlay always note-repeat/1 before and after NOTE REPEAT — do not trust overlay yet; overlay offset/meaning unproven, investigate against NOTE REPEAT/KNOB FX screens before companion following uses it. LED TX mapping pass: LED CC equals button note (9,11,36,40,53,54,55,73,74,75,80), values 0 off, 1 idle, 2 active, 3 SHIFT-function available, 6 SHIFT-function active; next build can assign Mirror lights from this. SHIFT+CHOP NOTE ON, SHIFT+LOOP REVERSE, SHIFT+SAMPLE SELECT Sample Save, SHIFT+TAP TEMPO METRO LED pass; SHIFT+16 LEVELS/MINUS/PLUS identity pass, function result not visible in state; SHIFT+NOTE REPEAT not captured this run. Synthetic safe batch (minus/plus/chop/loop/sixteen_levels/sample_select/note_repeat/tap_tempo) + MAIN VOLUME CC19 pass batch-level, restored; guarded synthetic erase/sample_record/seq_record not sent, synthetic record/erase still unknown. Kramer test-step preference: run all capture consolidated, not piecemeal, but physical steps must be detailed in one run — exact button/knob, expected screen, how to close/exit, what not to press.

## 0.3.32 review-branch rebuild (17 Dec 2026, branch opencode-phase3-review-20261217, uncommitted)

Consolidated rebuild per rebuild prompt, version stays 0.3.32, no merge/install/push/commit. Plain status by group:

1. Track View selection/loop/fades/probability: real in shared model (selection ticks, loop toggle/range, volume/filter/both fades, note probability incl 0-muted, preview, one-level undo). Model-only until unit hook pinned; applied:false.
2. Rec quantize/humanize/spread: real in shared model (grid quantize w/ strength, seeded humanize timing/velocity/length, spread by tick/tune/slice + semitone spread, preview, one-level undo). Model-only.
3. Sequences/song: real in shared model (CRUD, chain add/remove/move/clear, repeats, hold flag, per-step tempo, loop/once, current/next/selected fields, update_song_step). play_song routes via existing stock MIDI Program Change + Start; unit route partial, model-only.
4. Mutes per sequence: real in shared model (pad/track mute model, get/set/clear, solo field, recall on sequence switch, queue-timing field). Model parts labelled model-only in report; stock setting/storage real per prior evidence.
5. Metronome: real schedule model + browser preview count-in; routing to unit outputs stays placeholder (monitor-only, excludeFromRecordings true). Labelled placeholder in report.
6. Automation: real in shared model (name/type/owner fields fail-closed unknown, add point, preview erase, range erase, clear lane, collision-safe track+parameter filtering, thinningSupported false, countInGate unknown). ERASE+K1 capture wording removed from item 6. Model-only.
7. Page following: follow table/status in companion (mode, Time Correct/Sample Save popups, Project Save pending, overlay fail-closed, Mirror LEDs from surface LEDs). Popup-read route remains opt-in, applied:false until hardware proof.
8. PAD BANK + bank choice: real (tap cycle, held PAD BANK + pads 1-8, synthetic bank choice, LED truth, lag handling). Added disconnect watchdog: stale surface state (>5 s after last sync) fails closed, held PAD BANK releases, bank letter unknown. Companion bank display consistent on Mirror + status panel incl fail-closed note.
EXTRA: direct SHIFT one-tap strip in Mirror + inspector compact mirror (UNDO minus, REDO plus, CHOP, LOOP, 16 LEVELS, SAMPLE SELECT, TAP TEMPO) via existing remote_tap shift combo route; kShiftSafe/SHIFT_SAFE expanded with the same seven keys; note_repeat/erase/sample_record/seq_record/pads stay refused. LED wiring added for the 11 Mirror panel buttons using measured surface.leds identities (erase 9, note_repeat 11, sample_select 36, sixteen_levels 40, tap_tempo 53, plus 54, minus 55, sample_record 73, loop 74, chop 75, seq_record 80). MCP parity: set_note_probability + update_song_step added to TOOLS/PHASE3_TOOLS/test list; set_note_probability destructive-gated.

Reboot B2 disabled. autorun.sh untouched. companion/index.html metadata untouched. No decompiling. Native mod compile not run on this PC (toolchain limit); C++ checked by inspection; host tests updated in tests/mod/test_main.cpp.

## 0.3.34 review-branch build (18 Dec 2026, branch opencode-phase3-review-20261217)

Consolidated 0.3.34 build per the 0.3.34 prompt: all 44 proving gates removed, Companion sidebar restructured (Follow Unit top; Song, Tracks, Sample, Sequence, Mixer, Pad FX, Chop, Sample Select, Sample Record, Seq Record, File, Routing, Mirror, Phase 3 status-only, Settings), mock mode removed, disconnect redesign (disabled screen + Connect top + 4 s auto-retry), Reboot B2 removed, MIDI checklist removed (auto-detect only), Song DFOS Arrange view, test button source colours (SampQOL purple / DFOS yellow / overlap teal, temporary), Debug Black Box (companion-side best effort). Version 0.3.34 in kModVersion, COMPANION_VERSION, supervisor.sh, autorun.sh, settings.conf.example, supervisor-lib splash. C++ mod not compiled on this PC (no POSIX toolchain); C++ edits hand-checked. Approved page control tables unavailable from Kramer conversation memory: new pages built from the prompt key-page specifics only; controls with no unit command are reported decision-needed in the build report.

## Superseded next build list update (21 Dec 2026)

- This older section is decision history only and is not the next build list.
- The newer Next build scope section below wins wherever the two sections differ.
- Items in this older section that are not in the next build scope defer to later builds.

- Remove green success and red failure command panels from all Companion pages.
- Never add the green panel anywhere again.
- Output all panel messages in a scrollable Settings text area labelled "Log".
- Settings Log shows everything for debugging for now, including every successful automatic save.
- Show BPM immediately when entering the Song page, without editing first.
- Superseded: whole-chip and grip drag wording is replaced by timeline chip drag with no drag handle; full chip copy follows the pointer, original chip stays as a dimmed placeholder, drag starts after 6 pixels of pointer movement.
- Device move step in Song and Song Arrange: plain PLUS moves the current selected step right by one place, plain MINUS moves it left by one place, first step MINUS does nothing, last step PLUS does nothing, and selection becomes the moved step in its new place.
- Automatic sidecar save and startup restore of the last song.
- New empty project stays empty after reboot.
- Hard-coded default song is not the visible startup song.
- Unsaved song restores after reboot and adopts on first save only, never on load.
- Short debounce after edits and selection-only changes.
- Restore selected step, playhead bar, loop, and brace; never auto-start playback.
- Fingerprint fix using load-time project facts in the same build.
- Damaged sidecar untouched until the first new edit overwrites it.
- Missing remembered project checked once at startup only, with no mid-session auto-switch.
- Unsaved current project wins over a found remembered project on reboot.
- Settings label "Timing in between autosave": interval 60 seconds to 5 minutes, default 60 seconds.
- Settings label "Idle time before autosave, for crash recovery": 1 to 60 seconds, default 3 seconds.
- Continuous editing does not delay recovery beyond the configured interval.
- Settings label "Number of recovery copies to keep before overwrite": 10 to 100, default 20.
- Recovery history: dated copies in the WingmanQOL folder, not constant overwrite of one file.
- No small comments or explanations under those Settings labels.
- Autosave small dot in Companion only, at the far left, top corner of the header.
- Dot diameter is 8 pixels; idle state reserves the empty dot space, with no layout shift.
- No autosave dot on the device, in the Song overlay, on stock pages, or in Mirror.
- Dot colours: amber writing, green success for 1 second, red unresolved failure.
- One dot aggregates project recovery and sidecar Song save.
- Red remains until the failed write type succeeds and survives service restart and reboot.
- Hover shows "Autosave", the project name, the sidecar name, and the writing, success, or failure state only.
- No autosave progress bar blocking use.
- Settings Log shows everything.
- Settings Log keeps the newest 500 dated text messages and survives Companion reload, service restart, and reboot.
- Autosave covers project recovery plus sidecar Song save.
- Startup prompt chooses recovery or the saved project.
- Unsaved current work keeps priority; the remembered saved project does not auto-load over it.
- Cleanup keeps the newest configured number of recovery copies, default 20, and deletes older copies automatically.
- Each cleanup deletion writes a message in the Settings Log.
- Inside Song and Song Arrange, SHIFT encoder turn moves between tracks: clockwise selects the next track down, counter-clockwise selects the previous track up.
- SHIFT encoder turn no longer changes zoom; K3 remains BARS ACROSS and the K3 ZOOM label while SHIFT is held is removed.
- Inside Song and Song Arrange, SHIFT+MINUS is undo and SHIFT+PLUS is redo for Wingman Song changes only, not stock project changes.
- No new SHIFT labels for undo, redo, or track navigation.
- Status-line label while SHIFT is held is exactly "Shift+Mute - MUTE TRACK".

## Next build scope (21 Dec 2026)

- Superseded: the next build scope was Song persistence and sidecar autosave only for 0.3.56, which is built; the current build boundary is stated in the UI scope decisions section below.
- All other decided changes defer to later builds.
- Deferred does not mean optional.
- The order among deferred items is not decided in these documents.

### Next build: Song persistence and sidecar autosave only

- Automatic sidecar save and startup restore of the last song.
- A new empty project saved and then rebooted stays empty.
- The hard-coded default song is not the visible startup song.
- An unsaved song is restored after reboot.
- Unsaved song adoption happens on first save only, never on load.
- Loading a different project shows that project's sidecar song or an empty song, never the previous unsaved song.
- Save timing uses a short debounce after edits to avoid constant encoder writing; this is an approved deviation from immediate per-edit saving.
- Selected step, playhead bar, loop, and loop brace restore after reboot, and playback never auto-starts.
- Selection-only changes also save with debounce.
- Fingerprint uses load-time project facts, fixed in the same build.
- A damaged sidecar stays untouched until the first new edit overwrites it.
- A missing remembered project stays remembered and is checked once at startup only, with no constant checking.
- A remembered project found again on card insert does not auto-switch mid-session, and a current unsaved project stays current.
- On reboot, an existing unsaved current project wins over a found remembered project.
- Remembering a path does not overwrite the existing project file.
- Manual project load flushes pending edits first, then loads the chosen sidecar or an empty song, and never adopts the unsaved song.
- Saving a current unsaved project adopts the unsaved song on first save and updates the remembered path.

#### Song autosave decisions 1 to 8 (21 Dec 2026)

- Decision 1: debounce is 2000 milliseconds after the last edit, with no maximum wait during continuous editing.
- Decision 1: immediate saving happens on project switch, on the Save Project command, on Song overlay exit after edits, on transport stop after edits, and on first save adoption.
- Decision 2: the save failure warning appears in Inspector with exact wording "Song save failed".
- Decision 2: no other text is added in Inspector without a user decision on the exact wording.
- Decision 2: green and red panel removal, Settings Log, and the autosave dot stay deferred, so those panels stay as they are today in this build.
- Decision 3: card projects and internal-memory projects are both remembered in this build.
- Decision 3: internal-memory project paths are not silently refused.
- Decision 4: power-loss safe writing sits in the shared write routine for all files using it.
- Decision 4: the earlier Song-files-only wording is superseded.
- Decision 4: the build report lists every caller of the shared write routine.
- Decision 4: writes stay outside the model lock and outside playback, audio, and encoder paths.
- Decision 5: default Song steps are removed.
- Decision 5: hard-coded Sequence 1 to Sequence 4 are removed when no project is loaded.
- Decision 5: sequences loaded from a real project stay untouched.
- Decision 6: track selection alone does not save.
- Decision 6: the selected track is not restored after reboot.
- Decision 7: the playhead restores to the start of the saved bar only.
- Decision 8: project read opens and write opens are separated in this build.
- Decision 8: hardware testing proves save, save-as, and reboot behaviour before the build is called fixed.
- Decision 8: debug code is written in this build for later fixes.
- Decision 8: debug logging covers project read-open, project write-open, project close, project bind, sidecar write success, sidecar write failure, remembered project restore, unsaved song restore, first save adoption, load never adopting, empty project restore, damaged sidecar, fingerprint match, fingerprint mismatch, and missing remembered project.
- Decision 8: debug code does not change live behaviour and does not add screen text.
- Decompile finding: stock normal boot opens a small empty project, so startup restore loads the remembered project and sidecar itself.
- Decompile finding: the reference method separates save, load, and new through three different stock functions; method only, with no reference code copied.
- Decompile finding: the exact stock Save Project file route, direct path writing against temporary file plus rename, is still unknown.
- Current code finding: the helper hooks file open, fopen, and close routes today, and does not hook rename today.

### Later builds: decided changes deferred from the next build

- Project autosave recovery plus sidecar Song save, with dated recovery copies in the WingmanQOL folder, default 20 copies kept.
- Recovery cleanup keeps the newest configured number of copies, deletes older copies, and writes a deletion message in the Settings Log.
- Startup prompt chooses recovery or the saved project, with unsaved work keeping priority.
- Settings label "Timing in between autosave": 60 seconds to 5 minutes, default 60 seconds.
- Settings label "Number of recovery copies to keep before overwrite": 10 to 100, default 20.
- Settings label "Idle time before autosave, for crash recovery": 1 to 60 seconds, default 3 seconds.
- No small comments or explanations under those Settings labels.
- Green success and red failure panels removed from all pages, never added anywhere again; messages go to a scrollable Settings text area labelled "Log".
- Settings Log shows everything for debugging, including every successful automatic save; every message includes date and time; newest 500 messages are kept; the Log survives reload, restart, and reboot.
- Autosave dot in Companion only, no device, overlay, stock page, or Mirror dot; far left top corner of the header, diameter 8 pixels, idle space reserved.
- Dot colours: amber writing, green success for 1 second, red failure until the failed write type succeeds; red survives restart and reboot.
- Dot hover shows "Autosave", project name, sidecar name, and writing, success, or failure state only, with no percentage.
- SHIFT encoder turn moves between tracks, clockwise next track down and counter-clockwise previous track up; SHIFT encoder zoom is removed.
- SHIFT+MINUS undo and SHIFT+PLUS redo cover Wingman Song changes only.
- Plain PLUS moves the selected step right one place and plain MINUS moves it left one place; first step MINUS and last step PLUS do nothing; selection becomes the moved step.
- No new SHIFT labels for undo, redo, or track navigation; status-line label exactly "Shift+Mute - MUTE TRACK"; K3 ZOOM label removed, K3 stays BARS ACROSS.
- BPM shown when entering the Song page, without editing first.
- Timeline chip drag shows a full chip copy following the pointer with the original as a dimmed placeholder; drag starts after 6 pixels; click without drag selects the step.
- Bar and sub-bar markers start at bar 0 in the timeline area only, never on the track name, M, S, slider, and percentage area; the last bar marker must be visible.
- Loop brace overlapped text removed; Loop is on and off alone, Play Once removed, Loop on green brace and Loop off grey brace.
- Arrange track rows must contain cells matching the device and Mirror.
- Zoom slider plus Control key and mouse wheel, plain wheel scrolls, zoom centred on the playhead; visible range 2 bars across to 64 bars across.
- Superseded: Zoom beside Loop wording is replaced by the decided Arrange header order Loop, play button, Zoom, label exactly "Zoom".
- Selected step drag handle and its dragging code removed; Inspector Selected step edits properties; main Selected step panel removed.
- Superseded: choosing a sequence on the chip or device is replaced by the Inspector sequence chooser labelled exactly "Sequence", with rename row exactly "Name"; Repeats and Tempo edited in Inspector; Step and Bars display only.
- No text added in Inspector without a user decision; Companion page and unit page sync line removed with no replacement text.
- Selected step above Mirror in Inspector; Mirror replica unchanged.
- Timeline chips at the top of the timeline; separate Song panel and separate chip section removed; chip shows sequence name only.
- Step text, drag handle, bars and repeats text, and BPM text removed from the chip; those properties live in Inspector only.
- Timeline chip width dynamic with zoom and other changes; sequence name can be cut off; chip click selects only; chip drag reorders.
- Actual bar numbers in a separate row below the timeline chips, changing dynamically with the number of bars visible, including sub divided numbers when zoomed in.
- Bar number row click moves the playhead to the clicked position.
- Arranger expands to the available width when Inspector is hidden.
- Show and Hide inspector buttons replaced by a small edge arrow tab at the right edge, same height always, with no panel height change.
- Sidebar "Song", panel title "Arrange", and Inspector Song page label all become "Song Arrange".
- Play button in the Arrange header, next to the right of the Loop button.
- Superseded: the Arrange header order decision is resolved as Loop, play button, Zoom left to right.
- Superseded: the chip sequence-choosing decision is resolved by the separate Inspector sequence chooser; chip click selects only and chip drag reorders.

### UI changes scope with initial Song steps fix (21 Dec 2026)

- The initial Song steps fix is added to the UI changes build scope.
- No build starts from this scope order alone.
- Bug included in scope: loading a project can show an empty Arranger at STEP 0/0 and BAR 0 OF 0, even though sequences are in the song.
- Stock Song mode stores stock Song steps inside the project file.
- Current proven route loads Wingman Song steps from the sidecar only and throws away stock Song steps read from the project file.
- Fix choice B: build initial Wingman Song steps from the stock project song when no sidecar exists.
- Initial steps keep stock step order, sequence, repeats, and tempo.
- A readable Wingman sidecar wins over the stock project song.
- Sequence-only choice A: sequences with no stock Song stay empty in Wingman Arranger.
- Decision 1 choice A: initial steps on first load are marked dirty and autosave to a new sidecar after 2000 milliseconds.
- Decision 2 choice B: a damaged sidecar shows initial stock steps, the damaged file stays untouched until the first real Wingman edit, and no autosave happens before that edit.
- Decision 3 choice A: a step pointing to a missing sequence is kept, marked missing, and total bars and overlay bars agree.
- Decision 4 choice A: only the first stock song is used, stated plainly in the build report, with no song picker in this fix.
- Empty new project stays empty and load never adopts a previous unsaved Song.
- Debug logging records initial steps applied or not applied, with the reason.
- Reference comparison is method only, with no reference code copied.
- Superseded: the UI changes already listed under later builds form the rest of this scope wording is replaced by the explicit build boundary in the UI scope decisions section below.
- Superseded: the Arrange header order decision is resolved as Loop, play button, Zoom left to right.
- Superseded: the chip sequence-choosing decision is resolved by the separate Inspector sequence chooser; chip click selects only and chip drag reorders.
- Superseded: the New Sequence place decision is resolved as no adding of a brand new sequence in Song Arrange.
- Narrow layout remains a later decision.

### Colour decisions in UI changes scope (21 Dec 2026)

- Arrange header order: Loop, play button, Zoom left to right.
- Play button immediately right of Loop; Zoom slider after the play button.
- Inspector gets a separate sequence chooser; chip click selects only and chip drag reorders.
- Superseded: the Inspector Sequence row only renames wording is replaced by the separate Inspector sequence chooser labelled exactly "Sequence" and the rename row labelled exactly "Name".
- Superseded: the Inspector sequence chooser wording is resolved as chooser label exactly "Sequence" and rename row label exactly "Name".
- Device cells: gradient colour, brightest Track 1 to dimmest Track 16, red default, replacing multi colour cells.
- Chip colour per Song step; track colour per track.
- Timeline chip colour picker in Inspector under Selected step; selected-track colour picker also in Inspector.
- Fixed Ableton 70-colour palette only, arranged 7 columns by 10 rows, for chip and track.
- Exact Ableton colour values from a checked source table before build, source stated in the build report, no guessed values.
- Picker labels exactly "Step colour" and "Track colour".
- Step and track colours save in the sidecar, autosave after 2000 milliseconds, undo and redo included.
- Companion Arrange cells match device gradient exactly.
- Mute, selected, playing, missing, and playhead looks stay distinct from gradient at every brightness.
- Superseded: the Inspector sequence chooser wording decision is resolved as chooser label exactly "Sequence" and rename row label exactly "Name".
- Superseded: the New Sequence place decision is resolved as no adding of a brand new sequence in Song Arrange.
- Narrow layout remains a later decision.
- No build starts from this scope update alone.

### Hybrid cell visual in UI changes scope (21 Dec 2026)

- Inspector labels: sequence chooser exactly "Sequence", rename row exactly "Name".
- "Sequence" chooses an existing sequence for the selected Song step; "Name" renames the chosen sequence.
- No adding of a brand new sequence in Song Arrange, in the Inspector chooser, or in the Arrange header.
- Narrow layout deferred: current behaviour in this build, layout design later, not optional.
- Hybrid cell visual from 19 Dec 2026 is in scope with gradient cells.
- Non-empty cells painted; empty cells transparent.
- Real sample waveform peaks extracted from sample files on the MPC Sample, cached by path plus size, modified time, or hash.
- Note-velocity bars are the distinct fallback for MIDI-only, uncached, missing, unreadable, or still-loading tracks.
- No fake waveform painted.
- Gradient is cell colour; waveform peaks or velocity bars drawn inside the cell.
- Fix broken velocity scale: normalised 0 to 1 velocity must not be divided by 127 again.
- Fix broken velocity source: bars must use notes for the sequence each Song step plays, not one global track note list repeated in every step.
- Project loading must supply per-sequence track notes and sample assignments, or state plainly what remains unproven.
- Earlier limit to close: waveform peak extraction and cache were not delivered because per-track sample paths, sizes, and modified times were not exposed.
- Exact stock project fields remain unproven until checked against a real project file; no guessed field names.
- No build starts from this scope update alone.

### UI scope decisions in this build (21 Dec 2026)

- In this build only: Song Arrange UI, initial Song steps fix, colour, and hybrid cells.
- Deferred, not optional: project recovery copies, startup recovery prompt, Settings Log, autosave dot, Settings labels, and device controls.
- Keep saved track colours; red gradient default only where no saved colour exists.
- Step colour and Track colour palettes collapsed under their exact labels; click opens the 7 by 10 grid.
- Palette triangle indicator: right for closed, down for open.
- Track colour in its own Inspector section, heading exactly "Track", selected track name shown.
- Gradient linear: Track 1 full brightness, Track 16 at 55 percent brightness, equal steps between.
- Muted look stays distinct from dimmest Track 16 gradient cells.
- Waveform peaks at note positions inside the cell; velocity bars as fallback when sample peaks are unavailable.
- Performance: one canvas or one path per visible lane; visible window only; static cells separate from moving playhead.
- Performance: one fixed-resolution envelope per sequence and track; peaks extracted once per unique sample and cached.
- Performance: one background streaming extraction worker, no whole-file decode held in memory, no key detection.
- Performance: project load does not wait for peaks; velocity fallback until peaks are ready.
- Performance: peak data outside repeated state, undo history, and sidecar autosave payloads.
- Performance: build report states peak values per sample, cache cap, queue limit, visible redraw limit, and maximum drawn segments per lane.
- Independent zoom: Companion 2 to 64 bars across; device BARS ACROSS 4, 8, 16, 32.
- Loop button wording exactly "Loop"; green when on, grey when off; brace editable while off.
- Play button plays from the playhead; stop square while playing; click stops; triangle returns.
- Bar number row click snaps the playhead to the nearest beat.
- Superseded stale decision lines are marked superseded; the latest decided wording wins.
- No build starts from this scope update alone.

### Logged next-build scope after 0.3.61 install (22 Dec 2026)

- Fix Mirror and device Song Arrange showing 1 track only while Companion Arrange shows many sequence track rows.
- Fix Mirror inside Inspector cut off on the right and rescaled badly.
- Move Step color and Cell colour palette inside the popup menu; no separate dialog.
- Replace sequence track volume slider with a knob; knob must not increase row height.
- Volume value must be truthful; 0% while sound plays is wrong, and no fake volume control is kept.
- Song Arrange panel flows to browser bottom; sequence track rows rescale to a maximum row height.
- Double click cell previews that cell only.
- Add Stop button next to Play; double click Stop stops all playback immediately, mirroring MPC Sample double Stop.
- Song step chips show stored name plus actual sequence label in brackets, for example `Sequence 01 (Seq A01)`.
- Increase sequence track name width.
- Initial Song steps from stock Song use palette colours in sequence, left to right and row by row.
- Sequence tracks use gradient of the same colour, track 1 brightest.
- Zoom slider accepts mousewheel; zoom level shows under Zoom slider.
- Style browser scrollbar thinner, darker, rounded, no arrow buttons; keep native scrolling behaviour.
- Remove top status pills and connected address text.
- Remove top header Sequence label and dropdown.
- Fold button green when folded, off or grey when not folded.
- Build real stock Save Project sequence with synthetic surface keys and helper close-write confirmation before reporting stock saved.
- Empty Song with sequences present shows blank working grid for adding steps.
- No Song steps and no sequences shows `Record sequences to start arranging` instead of grid, with Loop, Play, Zoom, and Fold disabled.
- Open decisions remain open until decided: exact maximum track row height, exact track name width, exact zoom level wording, cell preview route and length, palette gradient scope per step column or whole Song, stock Save failure recovery and read-only or unsaved project behaviour.
- No build starts from this scope update alone.

### Logged next-build item 23 (25 Dec 2026)

- Item 23: Remove SMB and AFP completely.
- Remove all code and libraries supporting SMB and AFP.
- Remove packaged smbclient and afpcmd helpers.
- Remove File page Servers screen, server entry, discovery, browse, download, and copy-to-card routes.
- Remove SMB and AFP settings and stored server entries.
- Remove SMB and AFP build references, packaging references, and tests for those routes.
- Next-build items 20 and 22 are superseded by item 23 and must not be built.
- Item 15 File page Servers tab is removed by item 23.
- No build starts from this scope update alone.

### Next-build items 1 to 23, complete list (recorded 25 Dec 2026)

- Status: none built.
- Scope and order are decided by the project owner only.
- One consolidated build when authorised.
- Nothing builds without a literal go-ahead naming builder and exact action.
- Logged items stay pending until removal, completion, or scope change is approved.
- Item 23 supersedes items 20 and 22.

1. Arrange Mute silences the exact bank and pad row across the whole Song.
2. Arrange Solo silences non-solo rows. Solo on turns that track Mute off.
3. Device SHIFT+MUTE toggles exact bank and pad mute, dims the row, silences the part, no yellow pad flash.
4. Device plain MUTE mutes the exact bank and pad part in the selected Song step only.
5. Playhead selection starts playback at that exact position, not the step beginning.
6. Device double Stop stops playback immediately, including long ringing samples.
7. Hide Tracks from the Companion sidebar.
8. Pad Sample main waveform shows the selected sample, its name, and correct trim shading.
9. Pad Sample pads show a waveform inside each filled pad and the name label under it.
10. Pad Bank A to H buttons load that bank samples, names, and waveforms.
11. Pad grid fits the browser height. All four rows and the selected pad yellow glow are visible.
12. Warp BPM and Warp button run the real helper with pad sample, engine, BPM factor, and semitones, with plain result or error. Warp transient-to-BPM mapping is included in item 12 scope.
13. BPM and Semitone knobs, labels, and values look enabled only when the sample is not empty.
14. Companion Song Arrange click with Follow on opens device Arrange. Mirror must not claim it until the helper confirms.
15. File page uses the approved mockup with Back, Forward, Up, Inspector right, Internal and SD tabs red, orange selected. Servers tab is removed by item 23.
16. Pad Sample double-click .xpj loads it as a project, with unsaved-changes warning, buttons Load Project and Cancel.
17. File page Save is sidecar only. Hook stock save and load so the sidecar travels with the project.
18. Volume knob write-and-reload proof for mixable.volume, with backup, targeted patch, atomic rename, and unsaved-edits warning.
19. Warp CPU, latency, and quality ear test once the route works, both engines.
20. SMB and AFP hardware browse, download, and copy-to-card test with a real server. Superseded by item 23. Do not build.
21. Device encoder and buttons: SHIFT encoder track up and down, SHIFT+MINUS undo, SHIFT+PLUS redo, plain PLUS and MINUS move step right and left, K3 BARS ACROSS, SHIFT encoder zoom removed, no new SHIFT labels, BPM display on Song entry.
22. SMB and AFP helper lookup fix. Superseded by item 23. Do not build.
23. Remove SMB and AFP completely, all code and libraries supporting SMB and AFP, packaged helpers, File page Servers screen and routes, settings and stored server entries, build and packaging references, and tests for those routes.

Logged items not in items 1 to 23, never dropped without approval:

- Deferred autosave group: recovery copies, startup recovery prompt, autosave dot, Settings Log text area labelled Log, Settings labels and device controls.
- Narrow layout.
- Remote Screen Share Audio and USB host mode.
- Companion Song follow after SHIFT+PAD12 verification.
- Read-only demo sidecar fallback, paused.
- Companion drag handle becomes the dragged chip, full chip versus smaller label undecided.
- Device move-steps decision.

### 0.3.62 build, install, and test record (22 Dec 2026)

- 0.3.62 was built as one consolidated build of items 1 to 52 from the previous list.
- Build commits on review branch: b2b6cf4, fixes 9d426ff and f89f4a7.
- Host tests: 862 passed, 0 failed.
- Supervisor tests: 188 passed, 0 failed.
- Helper tests: 34 passed, 0 failed.
- 0.3.62 was packaged and installed to the MPC Sample card on 22 Dec 2026 at about 22:59 SGT.
- Card hashes checked against the zip itself: 262 ok, 0 bad, 2 preserved.
- Supervisor pins check passed on the MPC Sample: 241 pins.
- Settings, supervisor configuration, TLS, logs, and backups were preserved.
- No reboot and no merge were done by the installer.
- Hardware testing after install found the faults behind next-build items 1 to 22.
- Unverified, do not claim fixed: Companion Song follow after SHIFT+PAD12, Warp on hardware, volume write-and-reload, playhead offset, File folder Rename, Copy, and Move.
- No build starts from this record alone.
