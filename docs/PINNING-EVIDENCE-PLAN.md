# Pinning evidence plan — helper route (updated 13 Dec 2026)

Kramer approved adding the in-process helper 13 Dec 2026 and said
"go ahead" for measurement plus skeleton build. Install/enable on
the unit is a separate go-ahead. This build is VM-only.

## Plain-terms architecture

1. USB MIDI front door: pads, clock, sequence only. Mixer, EQ, FX,
   pages, save, stop-all are ignored there (hardware-proven).
2. Helper inside stock app pretends to be a finger: it inserts the
   same internal messages physical buttons/knobs send.
3. Helper skeleton 0.6.0 installed and verified pass-through
   (preload off): fingerprint fail-closed, watchdog, synthetic
   B2 behind flag plus measured ID, stubs honest.
4. Capture increment 0.7.0 (VM build, install separate go-ahead):
   supervisor preloads the helper to log surface bytes to
   WingmanQOL/logs/surface-capture.log (rx panel-to-stock, tx
   stock-to-panel, hex, timestamped, 4 MiB cap, one .prev kept),
   pass-through unchanged. Synthetic forced off in the preload
   environment. Off switch: helper.capture=false or
   helper.preload=false in settings, or WingmanQOL/helper.off
   file. Wrong firmware, failed pins, preload failure or stock
   not appearing all fall back to plain stock. Capture defaults
   on when keys are absent because installs preserve settings.
5. Capture fix 0.7.1 (installed, Yes-booted, replug cleared
   network wedge): supervisor resolved Control Surface by name,
   capture log written, Kramer B2 press reached Tune and the log
   identified B2 exactly: channel 1, note 13, press velocity
   127, release velocity 0, held about 119 ms, inside a 32-byte
   panel record (00 03 header, nanosecond timestamp, MIDI bytes
   at offset 16, zero padding).
6. Synthetic B2 0.8.0 (VM build, install separate go-ahead):
   one pretend B2 press only. Companion B2 tap writes a fresh
   trigger file; helper inside stock checks fingerprint,
   settings armed (helper.enabled + helper.synthetic_b2 +
   helper.b2_note=13), fresh trigger as heartbeat, then queues
   the exact 32-byte press record and the release record after
   the measured hold, watchdog forcing release on heartbeat
   expiry. Stale/repeated triggers ignored, second press while
   held refused, partial records never drained. applied:false
   until Kramer confirms Tune on the device screen.
7. Capture fix 0.7.1 background:
   0.7.0 installed and Yes-booted on the unit 13 Dec 2026, stock
   normal, B2 reached Tune, but no capture log was written: the
   helper watched a hard-coded /dev/snd/midiC0D0 while that boot
   put External MIDI on card 0 and Control Surface on card 1
   (stock had midiC1D0 open). Card numbers flip between boots.
   Fix: supervisor resolves the surface by name from
   /proc/asound/cards and logs the resolved path; if unresolved
   it passes "auto" and the helper resolves by name again at
   open time. Wrong-device watching fails closed (no log).

## Already pinned (applied: true via stock MIDI)

1. Pads: channel 1, notes 36-51 (PAD n = 35 + n), velocity kept.
2. Transport: MIDI Start / clock / Stop (Sync In: MIDI Clock).
3. Sequence select: Program Change (Receive Program Change:
   Sequence), verified on hardware.
4. Stop-all downgraded 0.6.0: MIDI Stop sent, but CC120/CC123/
   note-offs do not silence long samples (Kramer hardware test
   13 Dec 2026). True double-press Stop needs helper injection.

## Measurement session (next, with Kramer at unit)

1. Throwaway project, samples loaded, one control at a time.
   Screen results already logged 13 Dec 2026 (B1 Mix, B2 Tune,
   B3 Filter, PAD FX grid, KNOB FX cycles, SEQ A01 75.00 BPM,
   SAMPLE A12, MUTE yellow latch); ID numbers still need the
   capture log from the 0.7.1 preload, B2 first.
2. Log internal surface messages for: B1, B2, B3, SHIFT, PAD FX,
   KNOB FX, SEQ, SAMPLE, MUTE, STOP, PLAY, encoder turn/push,
   K1, K2, K3, MAIN VOLUME, FADER, PAD BANK, TAP TEMPO, ERASE.
3. Known from open-source scan, to confirm not assume: buttons
   channel 1 notes, pads channel 10, encoder CC100 relative,
   K1 CC16, MAIN VOLUME CC19, encoder push note 111, SAMPLE 6,
   SEQ 7. B1-B3, SHIFT, PAD FX, KNOB FX, K2, K3 IDs unknown.
4. Double STOP timing matrix: long one-shot, gaps 150/300/500/
   800 ms, playing and stopped, FX tail check.
5. SHIFT timing: SHIFT down, button down/up, SHIFT up, stuck-key
   check after each, safe combos first (SHIFT+SEQ, SHIFT+SAMPLE).
6. External MIDI CC emission capture same session (knobs per page).

## Targets after measurement, in order

1. Helper pass-through on unit: stock behaves stock, physical
   controls always win, watchdog release proven.
2. Synthetic B2 single control, throwaway, Kramer confirms
   Tune; install 0.8.0, set the three settings keys, reboot
   Yes, stock normal, then one companion B2 tap.
3. Double-stop surface synthesis, long sample silence confirmed.
4. Device sequence flash "Sequence: [name]" via display takeover,
   audio dropout check, screen release cleanliness.
5. Remote Screen mirror pixels via automatic login (protocol
   documented in MIT SampleScope; credential read from stock
   settings in memory only, never stored or logged; read-only
   probe login already succeeded on hardware, tile relay into
   the companion still to prove after install).
6. Page dispatch, SHIFT combos, knob page-focus control, mute.
7. Metronome in-process click, monitor-only, count-in.
8. Save/load gesture sequences screen-verified, never blind.
9. Phase 4 mixer/EQ/FX: page-focus knob control first; direct
   parameter addressing still unproven.

## Rules

1. Throwaway project only; no writes to real projects.
2. No guessed IDs or dispatch; fail-closed stays.
3. Each claimed pin needs hardware evidence plus Kramer's
   visual/audible confirmation before applied: true.
4. Standalone principle: helper lives on unit, companion only
   configures; flag exceptions.
5. Physical escape: helper never blocks physical controls, never
   leaves SHIFT/button stuck, releases on companion disconnect.


## Reference-mod alignment 0.9.1 (13 Dec 2026)

Kramer rule: same method as Reference-mod as far as possible, flag
deviation in every build report, confirmation before
building/installing deviation. Decisions 13 Dec 2026:
deviation 1 ok, deviations 2-5 follow Reference-mod, deviation 6 ok.

Aligned: autorun pin check, supervisor copied to /run and
started as systemd unit, firmware hash selects helper library,
helper copied to /tmp, stock service stopped and waited, bare
stock binary launched directly with setarch -R, stack limit
1 MB, MALLOC_ARENA_MAX=1, LD_PRELOAD, restart with helper on
exit, two short runs under 120 seconds fall back to supervisor
own-launch plain bare stock binary with setarch -R and no
preload, splash PNG through stock splash control socket,
temp-project decoy protection logic (move stock temp to
/data/WingmanQOLTemps, decoy in stock place), exit/crash log
on card, settings parser fix retained, B2 note 13.

Deviations flagged for Kramer confirmation:
1. One firmware only, 1.4.0.8 helper; Reference-mod ships
   per-firmware. Kramer: ok.
2. Bare stock binary direct. Aligned, no deviation.
3. setarch -R address-randomisation off. Aligned.
4. Fallback own launch plain stock. Aligned as directed.
5. Splash aligned. Temp decoy logic aligned but inactive:
   no independently created valid empty 1.4.0.8 decoy .xpj
   is shipped (third-party decoy not copied), and helper
   does not yet reopen protected temp project. Without a
   decoy asset supervisor leaves stock temp untouched.
   Needs Kramer confirmation / a stock-created empty
   template captured from his unit before activation.
6. Companion service started by supervisor before stock
   launch; Reference-mod has no companion service. Kramer: ok.

## Gadget MAC stability 0.9.2 (13 Dec 2026)

Kramer confirmed: unit MAC should not change across boots.
Evidence: host_addr fixed across captures, dev_addr random
per boot; USB network wedge after reboot, replug clears.

Method, reference-style: supervisor stops stock, refuses gadget
work while stock app runs, bind-mounts a modified gadget
scheme (only dev_addr patched to fixed locally administered
02:57:51:4d:50:43, settings usb.fixed_mac / usb.dev_addr),
restarts gadget once early before companion and stock launch,
verifies configfs dev_addr, logs identities before/after
(dev_addr, host_addr, ifname). Once per boot marker in /run.
Failure at any step: unmount, restart gadget on stock
scheme, log fallback, stock launch continues. Already-fixed
dev_addr: no scheme change, no restart. Off switch
usb.fixed_mac=false. Gated on pinned firmware 1.4.0.8.

Deviations flagged for Kramer confirmation:
1. One firmware only. Kramer: ok.
5. Temp decoy inactive, as 0.9.1. Still needs confirmation /
   stock-created empty template.
6. Companion service. Kramer: ok.
7. Fixed dev_addr purpose: Reference-mod scheme bind-mount method
   followed, but Reference-mod does not document pinning dev_addr
   (its scheme change is channel mask / sample rate).
   Kramer confirmed MAC stability itself 13 Dec 2026.
8. Scheme discovery: stock scheme path is not yet captured
   in VM evidence, so supervisor auto-discovers in az0x /
   usb-gadget scheme directories or uses GADGET_SCHEME from
   supervisor.conf; capture.txt now lists scheme candidate
   directories. If no scheme is found, MAC stability stays
   inactive, stock scheme untouched, log says so plainly.
   Hardware boot must confirm scheme found + identities
   verified before wedge is called solved; acceptance is
   ten reboots, no replug, ping/companion/audio/MIDI clean.

Deviation 5 update (0.9.2): independently authored empty
decoy created from scratch (tools/make-decoy.py, deterministic
gzip JSON, no tracks/sequences/samples, no third-party copy,
no stock template), shipped as wingman-decoy.xpj, pinned in
package, temp protection now activates (move real temp to
/data/WingmanQOLTemps, install decoy, sync, log). Remaining
deviation: stock-side validity of authored decoy is not
hardware-proven, and helper does not yet reopen protected
temp project. Real temp data is preserved aside regardless;
hardware boot must confirm stock accepts decoy temp place.

## Measured surface identities (13 Dec 2026, hardware session)

Method: one control at a time on firmware 1.4.0.8 with the
0.9.2 helper capture live, Kramer reporting the screen or pad
result in his own words after each cue, and each identity read
from the newest panel-to-stock records in
`WingmanQOL/logs/surface-capture.log`. Every record is the
32-byte panel wrapper with the MIDI bytes at offset 16. Button
presses send velocity 127 and releases send velocity 0. No
synthetic sends were made during the measurement session, and
nothing was saved.

- B1 is channel 1, note 12. Kramer reported the Trim screen.
- B2 is channel 1, note 13. The companion pretend-press
  changed the screen to Tune, and Kramer confirmed the change
  with his own eyes without touching the unit.
- B3 is channel 1, note 14. Kramer reported the Filter screen.
- SHIFT alone is channel 1, note 49. The screen stayed on
  Filter, and SHIFT-held combinations remain a separate pass.
- PAD FX is channel 1, note 1. Kramer reported the Latch
  screen.
- KNOB FX is channel 1, note 0. The screen stayed on Latch,
  with Frequency and Resonance shown at the bottom.
- SAMPLE is channel 1, note 6. Kramer's photo showed the A01
  Fav Kick sample screen.
- SEQ is channel 1, note 7. Kramer's photo showed the Seq A01
  screen at 75 BPM.
- MUTE is channel 1, note 43, measured twice. The first press
  lit all pads yellow with the screen unchanged, and the
  second press released the yellow lights with the screen
  unchanged.
- STOP is channel 1, note 81, measured in the stopped state
  and again during the Disk Too Slow recovery. The double
  STOP press in that recovery began its second press about
  230 milliseconds after the first.
- PLAY is channel 1, note 82. Playback started from the real
  project, and the Disk Too Slow warning appeared, which
  remains a separate finding for later investigation.
- K1 is channel 1, control change 16, sending absolute values
  that step by one, increasing clockwise and decreasing
  counter-clockwise.
- K2 is channel 1, control change 17, sending absolute
  values. It started at the maximum value of 127, stepped
  down to 117, and stepped back up by one to 118.
- K3 is channel 1, control change 18, sending absolute values
  that step by one, increasing clockwise and decreasing
  counter-clockwise.
- The main encoder turn is channel 1, control change 100,
  sending relative steps, with clockwise sending value 1 per
  click and counter-clockwise sending value 127 per click.
- The main encoder push is channel 1, note 111, with no
  screen change reported.
- The fader is channel 1, control change 20, sending absolute
  values that step by one. The upward move stepped from value
  55 through value 71, and the return move stepped down from
  value 70 through value 56, while Kramer reported that the
  volume bar on the left changed. The fader therefore ended
  two steps above its implied starting value of 54, although
  nothing was saved.

Honest details that stay attached to this session are that the
knob return turns did not restore the exact starting values,
because K1 ended two steps high, K2 ended nine steps below its
maximum starting value, and K3 ended eight steps low, and that
the Disk Too Slow warning interrupted playback and needed a B2
tap on OK plus a double STOP press to recover. The wedge
count later reached three measured boots with Reference-mod boot
order and MAC pinning off, and Kramer then directed the next
build to move back to MAC pinning on.

## General surface control 0.10.0 (13 Dec 2026, VM only)

The helper now queues one pretend action at a time for every
measured identity above, behind the same gates as the proven
B2 press: firmware fingerprint, explicit settings arming,
fresh trigger as heartbeat, watchdog release, one action
only, unknown identities refused rather than guessed.
Buttons press and release after a 120 ms hold, SHIFT
combinations queue SHIFT first and release it last, absolute
knobs and fader send the target value, and the encoder sends
one relative message per click. The service accepts
remote_tap for buttons and remote_control for absolute values
and encoder steps, and it honestly reports applied:false with
verify pending for every control, because only B2 is
hardware-proven so far. The companion sends real values from
the K1, K2, K3, and fader knobs, relative encoder clicks, and
every measured button from the Mirror page.

Deviation list for this build, flagged per standing rule.
One firmware only and the companion service remain confirmed
by Kramer. The Reference-mod boot route is unchanged. Decoy
protection is now inactive by default, because the authored
decoy was rejected by stock on hardware, and it only runs
when explicitly enabled after a valid decoy is proven in a
throwaway test. Legacy B2 arming settings also arm the
general path, because B2 is one of the measured controls and
the card already carries those settings. SHIFT combinations,
double STOP, and every non-B2 control still need their own
hardware proof before any of them is claimed as working.

## MAC pinning 0.11.0 (14 Dec 2026, VM only, not installed)

Kramer directed the next build to move back to MAC pinning on.
The evidence behind that direction is three measured boots in
a row wedged with Reference-mod boot order in place and MAC pinning
off, with the USB replug clearing the link each time. This
build therefore ships `usb.fixed_mac=true` in the packaged
settings, treats an absent `usb.fixed_mac` key as pinning on,
treats `usb.fixed_mac=false` as the only off switch, and
refuses any other value without touching the stock scheme.
Installs that preserve an existing card settings file must
write `usb.fixed_mac=true` cleanly, because a preserved false
line would otherwise keep pinning off by design.

The pinning route is unchanged from the Reference-mod method. The
supervisor stops stock, refuses gadget work while the stock
app runs, bind-mounts a modified scheme copy that patches only
the unit identity, restarts the gadget once early before the
companion and stock launch, verifies the fixed identity, and
returns to the stock scheme on any failure. The original Akai
scheme file is not permanently modified. Every boot now also
logs one wedge measurement evidence line naming the pinning
mode, the result, the fixed identity, and the gadget
identities, so repeated reboots can be counted honestly. The
wedge is not called solved until ten consecutive reboots pass
with a Yes answer each time, no replug, and ping, companion,
audio, and MIDI clean every time.

The proven 0.10.0 surface control is carried forward
unchanged. Page buttons, SHIFT, PAD FX, KNOB FX, SAMPLE, SEQ,
MUTE, STOP, PLAY, encoder push, encoder turn, K1, K2, K3, and
fader pretend actions were hardware-proven in batches on
14 Dec 2026. SHIFT combinations and synthetic double STOP
remain unproven. Decoy protection remains inactive by
default, because the authored decoy was rejected by stock on
hardware and a valid decoy still needs a throwaway proof plus
helper reopen before protection can move the real temp
project again.

Deviation list for this build, flagged per standing rule.
Only firmware 1.4.0.8 is supported, and Kramer already
confirmed that this is acceptable. The bare stock binary
direct launch with address randomisation off follows the
Reference-mod method. The fallback own-launch plain stock route
follows the Reference-mod method as directed. The splash remains
aligned, while decoy protection inactive by default is a
deliberate deviation until a valid decoy is proven. The
companion service started by the supervisor was already
confirmed by Kramer. Legacy B2 arming also arming the general
surface path remains a convenience deviation. Fixed MAC
identity uses the Reference-mod scheme method for a different
purpose, because Reference-mod does not document pinning the unit
identity, and Kramer confirmed the pinning direction. Scheme
discovery remains uncaptured on the unit, so a missing scheme
leaves pinning inactive with stock untouched and the evidence
line saying so plainly.
