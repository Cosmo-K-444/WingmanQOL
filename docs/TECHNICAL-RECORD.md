# TECHNICAL RECORD

- Recorded 25 Dec 2026.
- Neutral voice record for builders.
- Next-build item 23 removes SMB and AFP completely. Older SMB and AFP scope in this record is superseded and must not be built.
- Stock Save final route is SampQOL route, File page Save sidecar only. Older synthetic stock Save wording is superseded.
- No build starts from this record alone.

# WingmanQOL — technical facts

Measured identities, proven routes, and fault root causes. Current version and pending decisions are in `~/memory/topics/wingmanqol.md`; open this file before surface, Mirror, browser-audio, popup, install, or Phase 3 route work.

## Card and boot layout

- project owner card in the unit is 64GB (exFAT, 58.6G volume), not the 256GB card in an earlier photo.
- `autorun.sh` sits at card root and is never renamed, hidden, or moved. WingmanQOL files live under `autorun/WingmanQOL/`. No SampleBoot.
- Ask-once is hardware-proven since 0.3.18: first Yes boots with no second autorun prompt, `autorun.sh` untouched, so crash/improper-shutdown recovery still works. The duplicate guard also works: a second autorun run is refused before staging.
- SampQOL boot pattern WingmanQOL follows (method only, no copied code): autorun, pin check, supervisor copied to `/run`, firmware-hash library selection, library copied to `/tmp`, stop stock, direct-launch stock with `LD_PRELOAD`, restart with mod, two short runs fall back to stock, crash logs to card.
- MAC pinning on, helper/surface armed, decoy protection inactive and doubly gated; preserved settings/supervisor are kept hash-identical across installs (merged settings values are in the last section).
- Animated boot logo hardware-proven from 0.3.17. Earlier failures (companion static-path 404 in 0.3.15, splash 1/26 frames) are fixed history, not current faults.
- Companion is HTTPS on 7443. project owner decided 18 Dec 2026 to remove HTTP 7411 completely: no bind in any mode, no HTTP fallback when HTTPS/service is off or settings are unreadable; remaining 7411 references only historical or closed-port tests. Spec: `VM working file`.

## Packaging lesson (18 Dec 2026, 0.3.36)

- Root cause of the 0.3.36 packaging fault: CRLF scripts/configs copied from Windows, pins generated before LF normalisation, backslash zip paths. Muse also introduced an asterisk pin-format fault, owned and fixed.
- Rules now in repo (`.gitattributes`, Antigravity note): never copy CRLF into staging/package; generate `mod-pins.conf` only after LF conversion, format hash + two spaces + relative path, no asterisk; zip with forward-slash paths only; scan staging and zip for CR/backslash before reporting ready.

## Surface identities (measured 13–16 Dec 2026)

- Channel 1, 32-byte panel record, MIDI offset 16.
- B1 note 12 Trim, B2 note 13 (pretend-press Tune proven), B3 note 14 Filter, SHIFT note 49, PAD FX note 1 Latch, KNOB FX note 0, SAMPLE note 6, SEQ note 7, MUTE note 43 twice, STOP note 81, PLAY note 82.
- K1 CC16, K2 CC17, K3 CC18, all absolute. Encoder CC100 (cw 1, ccw 127), encoder push note 111, fader CC20 absolute. MAIN VOLUME CC19 passed in synthetic batch.
- REC GAIN has no surface CC (analogue-only panel-wise).
- Physical pads: channel 10 surface notes, all 16 measured. Companion pads send synthetic surface presses (not external MIDI notes 36–51, which played samples without switching the selected pad); PAD 1/5/13/16 play once and switch the screen pad, hardware-proven.
- True held SHIFT: companion SHIFT lock/hold send real SHIFT down/up with lease/watchdog release on disconnect; A04 labels change to Loop Lock/Normalize/Flatten and return, hardware-proven. Local-browser-only SHIFT state was the earlier fault.
- PAD BANK: channel 1 note 35, press velocity 127, release 0. Alone it cycles one bank on release. Held PAD BANK + PAD 5 jumped bank A→E with screen unchanged, pads 1–8 red with white current-bank marker moving pad 1→pad 5, yellow restore on release; bank E committed on PAD 5 press (~52 ms), bank-choice display ~336 ms after PAD BANK press. Bank-letter LEDs are channel 1 CC57–64 (A off / E on directly proven); PAD BANK LED CC35.
- LED CC equals the button note; values 0 off, 1 idle, 2 active, 3 SHIFT-available, 6 SHIFT-active. The helper writes the observed bank letter to `/tmp/wingman-pad-bank` on change only; it is unknown until stock sends a letter.
- Bounded knobs confirmed at 7:00/12:00/5:00 positions; double-press STOP itself works.
- Disk Too Slow warning during PLAY: B2 OK plus double STOP (230 ms) recovery.
- Decoy identity was rejected; decoy protection stays skipped/inactive.

## Mirror and Remote Screen auto-login

- Remote Screen lives in the stock MPC app (TCP 7447, custom binary, PBKDF2/HMAC mutual proof, compressed changed tiles), not az0x-webserver.
- The password is a persisted stock setting, `Enhancements.RemoteScreenPassword`, in `/data/Settings/MPC Sample/MPC Sample.settings`; generated only when empty, so it should survive reboot/toggle. This corrects SampleScope's changes-on-toggle claim. Never print, log, store, or echo the value or its length. Settings-path spec: `VM working file`.
- Read-only probe 14 Dec 2026: key present and non-empty, one temporary in-memory local login verified server proof, 320×240 geometry plus first frame received, clean disconnect, no state changed. Private report outside the repo: `VM working file`.
- Auto-login built into 0.12.0 at project owner approval: on-unit service reads the credential from the settings file, keeps password/derived key only in memory, clears them after login or failure, view-only relay only while a companion Mirror page is polling, no control or audio-sharing messages. Live mirror pixels hardware-proven 14 Dec 2026; login cycling traced to solid-colour tile format 3, fixed in 0.12.2, reboot-proven. project owner: "mirror is qorking, no issues noted" [sic].
- Companion never asks for a password. If the password is missing, Mirror is blank with the exact message "Disconnected. Set password for remote screen in device Settings" plus device steps: hold SHIFT + PAD 8 (MIDI CONFIG), scroll/select Dev Enhancements (Beta), turn on Remote Screen; the unit generates/displays Address and Password.
- Deviation flagged: the Akai route depends on beta Dev Enhancements, Remote Screen being on, firmware 1.4.0.8 behaviour, and an undocumented settings key, versus SampQOL framebuffer capture.
- Still unproven: persistence after Remote Screen off/on, coexistence with the official viewer, measured fps/CPU, audio stability while viewing. Akai vs SampQOL mirror performance is unmeasured on his unit: Akai likely smoother/lighter but password-bound; SampQOL passwordless but below 20 fps and heavier.
- Mirror layout locked from project owner photo of his real unit (`assets/mpc-sample-front-panel-reference.jpg`): B1–B3 labels on buttons, A–H bank letters change with bank, no MAIN VOLUME decoration, screen enlarged with centre aligned to K2 centre, B1–B3 span screen width, whole panel scales to window, disconnected state is an overlay over a blank screen so the UI does not shift, knob indicator lines follow knobs when resized, encoder has no indicator line, inspector encoder is an endless knob with push, plain sidebar logo with two wings and no text (same for all app icons). Pad bank indicator matches the reference photo; keep the last known bank letter while stale, never flicker to A.
- Known Mirror bug noted 17 Dec 2026 on the OpenCode rebuild: bank A and E flickered back and forth with any action while PAD BANK status reported unknown/disconnected/stale/fail-closed. Agreed fix: remove the PAD BANK watchdog fail-closed gate, keep last known letter, show stale status separately, allow PAD BANK action while stale. Cause not proven.

## Browser audio

- Resolved 15 Dec 2026: the fault was a stale Windows endpoint, not the MPC. Windows rejected its own stored 18-channel capture format (`GetMixFormat` AUDCLNT_E_UNSUPPORTED_FORMAT), which Chrome reported as NotReadableError and Audinaut misleadingly as device-in-use. Stock scheme, WingmanQOL scheme, and live gadget are all stereo (p_chmask=c_chmask=3, 44100 Hz); no stock USB channel-count setting exists; the 18-channel format was a stale cached endpoint, likely from an earlier 16-USB-outputs enumeration (exact boot unproven). No stereo gadget patch is needed.
- Fix that worked: removed only the MPC Sample Audio MEDIA device instance (drivers kept, backup under `C:\Users\local user\Documents\WingmanQOL-backups\`), Windows re-enumerated mic and speakers as stereo, WASAPI probe succeeded. Replug alone did not clear it.
- Hardware-proven: Browser output starts on Microphone (MPC Sample Audio), exact MPC, 2ch/44100 Hz, ~10 ms reported output latency, sound heard through Scarlett, and the Audinaut MPC→Scarlett route works without device-in-use. project owner: "yes all working".
- Companion browser audio auto-selects MPC Sample, shows the exact error, uses a constraint ladder, and never silently uses the Scarlett mic. HTTPS is required (plain HTTP gave no permission prompt).
- Future enhancement logged only: a Routing option using Remote Screen Share Audio (`Enhancements.RemoteScreenShareAudio`, default off). project owner thinks latency may be better because Akai built it with Remote Screen; measure delay/crackle/mirror smoothness against Browser output and Audinaut before claiming anything.

## Shutdown and Reboot B2

- Shutdown REA (private report `VM working file`, outside repo): the shutdown modal is fixed two buttons No/Yes with no B2 entry; power press is a stock-app event; Yes runs the planned WillShutDown sequence ending in sync, 0.5 s wait, `poweroff -w` exec, never returns; a stock reboot executor exists but is wired only to the serial-number flow; whether Yes auto-saves unsaved changes versus temp/AutoSave only is unproven.
- Reboot B2 never worked: 0.3.18 listened for the wrong LED message type; 0.3.19–0.3.20 B2+B3 shut down instead of rebooting, and 0.3.20 Yes boots self-shut-down/self-rebooted from A01 about a minute after stock launch (orderly shutdown requested outside the supervisor, exact requester never proven; plain-stock No boot stayed on).
- 0.3.21 disabled Reboot B2 in code and hardware-passed. History is in `docs/REBOOT-B2-HISTORY.md` in the repo. project owner decided 17 Dec 2026 to remove the Reboot B2 code entirely; verified absent from program source at GitHub head `eeb8f11` on 19 Dec 2026 (documents/history and old tests only). No more asking, testing, or gates related to it. Do not resume or retest Reboot B2.

## Popup-read

- 0.3.28 armed popup-read and crashed stock twice at startup (rc=139); 0.3.29/0.3.30 opt-in proof boots crashed rc=135 SIGBUS. Do not re-arm popup-read as built in 0.3.28–0.3.30.
- Root cause found by project owner and verified in code 16 Dec 2026: `kPopupVeneerWords[1]` in `mod/include/wingman/helper.hpp` was `0x58000090` (`ldr x16, #16`) at veneer offset +4, so the literal load read +20, while `makePopupVeneer` writes the 64-bit trampoline pointer at +16; `br x16` jumped through a misread half-pointer. Correct word is `0x58000070` (`ldr x16, #12`). The old host test asserted the wrong word and literal offset separately without decoding the PC-relative target, so it passed; the regression test must decode the target.
- 0.3.32 ran clean with popup-read on; consolidated capture done 16 Dec 2026: Time Correct popup 0x3100 and Sample Save 0x30fc proven open/B1 close to none 0x3080; Project Save unknown (do not use the guessed 0x30fb from the Gemini report); mode IDs sample 0x20a8, sequence 0x20ac, file-load 0x20aa pass; overlay always note-repeat/1, do not trust it; guarded synthetic erase/record not sent; SHIFT+NOTE REPEAT not captured that run.
- Popup following was unknown/`applied:false` before the veneer fix; report real/model/placeholder status plainly and never claim an unproven route works.

## Phase 3 REA findings (15 Dec 2026, private report outside repo)

Private report: `VM working file`. No firmware code copied. REA narrows capture; it does not replace hardware proof, and project owner has since removed proving gates (see main file), so these are route facts, not blockers.

1. Track View: no stock Sample Track View screen, Step Edit list only; sequence loop on/start/end data is real; selection/fades would be a WingmanQOL layer over stock data.
2. Quantize: Rec Quantize/Time Correct real, division/swing only, no strength field; Humanize is shared larger-MPC code, not an AC50 screen; Spread is not a note feature. Strength/Humanize/Spread are WingmanQOL transforms.
3. Song: AC50SongMode, controllers, current/next, and song-step sequenceIndex+repeats are real; entry blocked while playing; switch-commit/repeat-zero exact behaviour unknown.
4. Mutes: `trackMutePerSequence` bool, default on, preferences sync both ways, per-track mute serialised; runtime recall mechanism, solo, and switch timing unknown; restore the original setting after any A/B test. The group 4/5 evidence run gave unknown verdicts both ways; do not rerun the flawed manual design or ask project owner to read the TRACK MUTE STATE PER SEQUENCE value.
5. Metronome: sound/play mode/count-in mode (Off/Record/Record+Play)/rate/volume/output real; tick-aligned click note into the metronome program; output names, count-in bar source, and recording exclusion unproven.
6. Automation: SequenceEvent records keyed by parameter id+owner; stock eraser dialog/predicate/undo real; hold ERASE+pad is Clear Pad, not automation erase; safe external range-erase route unproven.
7. Page following: central vetoable mode dispatch; committed mode/popup separate from requested; Sample/Sequence synthetic buttons remain safest; committed-field polling would be a new hook/deviation.
8. PAD BANK: input and LEDs as measured above; LED state values 0/1/2 meaning unknown at REA time (later capture gave 0/1/2/3/6 meanings above); no new identity capture needed.

Manual-first check: `VM working file`. Do not retest documented stock behaviour or already-proven routes. Where confirmation is needed, prefer automated checks — synthetic measured presses plus log, Mirror screen compare, LED log, throwaway project/settings file compare, companion API state, audio waveform check, observe-only helper instrumentation with non-blocking limits — and reserve manual capture for unknown physical identities or final screen/ear/feel judgement, with project owner report overriding guesses.

## Internal memory paths (checked 18 Dec 2026)

- Internal data area is `/data`; stock temp project under `/data/TempProjects/...`; card projects under `/media/MPC Sample/MPC-Sample/Projects/...`. Exact internal Projects/Samples folder names are not proven by repo evidence alone.
- The File page Internal tab maps to `/data` allow-list discovery, never a card folder named `Internal`; block system/factory/rootfs/content; TempProjects is read-only evidence only; show an unavailable message if no allowed user folder exists. Spec: `VM working file`.
- Stock Save Project writes decoded WAV into ProjectData via WaveFileWriter, forces `.wav`, and does not copy/reference original FLAC/MP3; Sample Save defaults `.wav`. The sidecar must record the original source.

## Card settings, display-probe, fonts, Melodee/SMB (19 Dec 2026)

- **Preserved merged `settings.conf`** (hash `2744841b3c90bd8c613d40476f2153c7b574f3dd0a4d94b461b50efbf28ab003`, walked through with project owner 19 Dec; preserved at every install since, with supervisor.conf/TLS/logs/backups): `helper.enabled=true`, `helper.synthetic_surface=true`, `helper.ask_once=true`, `helper.popup_read=true`, HTTPS only (`service.port` removed), `helper.reboot_b2` line removed, comments in zip wording. Zip defaults differ (helper/synthetic/popup_read false) — never overwrite preserved settings with zip defaults, and filter nothing from an install without project owner approval; walk every differing setting.
- **Install verification:** card file hashes against the zip manifest itself (typically 51 ok, 0 bad, 2 preserved skipped), except settings/supervisor/TLS project owner chose to preserve; pins 35 ok alone proves nothing (0.3.36 supervisor.sh miss). Old companion JS assets accumulate on card; do not delete without approval.
- **`display-probe.txt`** at `autorun/WingmanQOL/logs/display-probe.txt`, written unconditionally on supervisor boot start (overwrites each start, failure swallowed); 0.3.41 added fsync/sync log flushing. Logs in `autorun/WingmanQOL/logs`: capture.txt, last-exit.log, service.log, service.pid, supervisor.log, surface-capture.log (+.prev), wingman.log, display-probe.txt.
- **Fonts/freetype (checked 19 Dec):** fonts at `/usr/share/fonts/ttf` (12 Liberation Sans/Mono/Serif, fc-list agrees, no other .ttf/.otf under /usr, /opt, /content); `libfreetype.so.6` at `/usr/lib` and `/lib`, symlink to `libfreetype.so.6.20.1` (722,848 bytes, AArch64), no direct ldd line in stock program/wingman-service/libwingmanqol.so — runtime dlopen is the route.
- **Melodee / stock network (checked 19 Dec):** uses stock USB-C network gadget (usb0, 192.168.155.1/28, DHCP server, Developer Mode + Yes prompt), adds mDNS/SMB server; its sample-base fixes a firmware 1.4 machine-id overlay fault that can make networkd drop usb0 after gadget rebind/replug. Stock SSH root@192.168.155.1 works when device booted stock/no Wingman and USB network answers; answering No at first prompt runs no autorun/SSH.
- **SMB client:** possible, best as userspace SMB2/3 client in the service (firmware 1.4 blocks own kernel modules; stock smbclient/CIFS unproven; needs LAN route via computer sharing).
- **Song overlay display route:** 0.3.42 DRM ioctl suppression (block SETCRTC/PAGE_FLIP/DIRTYFB/ATOMIC, restore fb_id) froze LCD/Mirror in exit sequences; 0.3.47 replaced it with non-suppressing DRM FB_ID redirect and project owner reported SHIFT+PAD12 LCD freeze fixed. KNOB FX is not a Song Arrange exit button (project owner, 20 Dec 2026).
