#!/bin/sh
# Supervisor logic tests: fallback counting, firmware classification,
# pin verification, write guard. Sources the library only; launches
# nothing and touches only a temp directory.
set -u
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
# shellcheck disable=SC1091
. "$ROOT/mod/scripts/supervisor-lib.sh"

failures=0
check() {  # check <description> <expected> <actual>
  if [ "$2" != "$3" ]; then
    echo "FAIL: $1 (expected '$2', got '$3')"
    failures=$(( failures + 1 ))
  else
    echo "ok: $1"
  fi
}

# Short-run counting and fallback after 2 short runs.
count=0
count=$(wm_next_short_count "$count" 30 120)
check "one short run counts 1" 1 "$count"
if wm_should_fallback "$count" 2; then fb=yes; else fb=no; fi
check "no fallback after 1 short run" no "$fb"
count=$(wm_next_short_count "$count" 45 120)
check "two short runs count 2" 2 "$count"
if wm_should_fallback "$count" 2; then fb=yes; else fb=no; fi
check "fallback after 2 short runs" yes "$fb"
count=$(wm_next_short_count "$count" 600 120)
check "long run resets count" 0 "$count"

# Firmware classification against pins.
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
printf '# comment\n1.4.0.8 aaaa1111\n' > "$TMP/firmware-pins.conf"
check "known hash classifies" "1.4.0.8" \
  "$(wm_classify_firmware aaaa1111 "$TMP/firmware-pins.conf")"
check "unknown hash is unknown" "unknown" \
  "$(wm_classify_firmware bbbb2222 "$TMP/firmware-pins.conf")"
check "missing pins file is unknown" "unknown" \
  "$(wm_classify_firmware aaaa1111 "$TMP/nope.conf")"
check "empty hash is unknown" "unknown" \
  "$(wm_classify_firmware '' "$TMP/firmware-pins.conf")"

# Mod pin verification.
mkdir -p "$TMP/WingmanQOL"
printf 'library-bytes' > "$TMP/WingmanQOL/libwingmanqol.so"
pin=$(sha256sum "$TMP/WingmanQOL/libwingmanqol.so" | awk '{print $1}')
printf '%s  libwingmanqol.so\n' "$pin" > "$TMP/mod-pins.conf"
if wm_verify_mod_pins "$TMP/WingmanQOL" "$TMP/mod-pins.conf"; then r=ok; else r=bad; fi
check "good pin verifies" ok "$r"
printf 'tampered' > "$TMP/WingmanQOL/libwingmanqol.so"
if wm_verify_mod_pins "$TMP/WingmanQOL" "$TMP/mod-pins.conf"; then r=ok; else r=bad; fi
check "tampered file fails pin" bad "$r"

# Write guard.
if wm_write_allowed /card /card/WingmanQOL/logs/x.log; then r=yes; else r=no; fi
check "WingmanQOL write allowed" yes "$r"
if wm_write_allowed /card /card/Projects/song.wmqol; then r=yes; else r=no; fi
check "sidecar write allowed" yes "$r"
if wm_write_allowed /card /card/Projects/song.xpj; then r=yes; else r=no; fi
check "project write refused" no "$r"
if wm_write_allowed /card /card/WingmanQOL/../autorun.sh; then r=yes; else r=no; fi
check "traversal write refused" no "$r"

# Dry-run supervisor + gadget script change nothing.
mkdir -p "$TMP/card/WingmanQOL/scripts"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" \
  "$TMP/card/WingmanQOL/scripts/"
out=$(WINGMAN_CARD_ROOT="$TMP/card" WINGMAN_DRY_RUN=1 \
  sh "$TMP/card/WingmanQOL/scripts/supervisor.sh" 2>&1)
case "$out" in
  *"dry-run"*) r=yes ;;
  *) r=no ;;
esac
check "supervisor dry-run with unknown firmware falls back" yes "$r"
out=$(sh "$ROOT/mod/scripts/usb-gadget.sh" 2>&1)
case "$out" in
  *"dry-run: nothing changed"*) r=yes ;;
  *) r=no ;;
esac
check "gadget script dry-run by default" yes "$r"

# Capture-on-boot against a fake root: read-only, one output file.
FAKE="$TMP/fakeroot"
mkdir -p "$FAKE/usr/bin" "$FAKE/etc/systemd/system" \
  "$FAKE/lib/systemd/system" \
  "$FAKE/sys/kernel/config/usb_gadget/ac50/functions/ncm.network" \
  "$FAKE/sys/kernel/config/usb_gadget/ac50/functions/uac2.audio" \
  "$FAKE/sys/kernel/config/usb_gadget/ac50/functions/midi.midi" \
  "$FAKE/sys/class/udc" "$FAKE/proc/asound" "$TMP/stubbin" \
  "$TMP/capmod/logs"
printf 'stock-binary-bytes' > "$FAKE/usr/bin/MPC Sample"
printf 'helper-bytes' > "$FAKE/usr/bin/akai-helper"
printf 'unrelated' > "$FAKE/usr/bin/unrelated-tool"
printf 'ID=fakeos\nVERSION_ID=1.4.0.8\n' > "$FAKE/etc/os-release"
printf '[Service]\nExecStart=/usr/bin/MPC Sample\n' \
  > "$FAKE/lib/systemd/system/ac50.service"
printf '[Service]\nExecStart=/usr/libexec/az0x-usb-gadget %%i\n' \
  > "$FAKE/lib/systemd/system/az0x-usb-gadget@.service"
_g="$FAKE/sys/kernel/config/usb_gadget/ac50"
printf 'fcc00000.usb\n' > "$_g/UDC"
printf '0x09e8\n' > "$_g/idVendor"
printf '0x004e\n' > "$_g/idProduct"
printf '02:00:00:00:00:01\n' > "$_g/functions/ncm.network/dev_addr"
printf '02:00:00:00:00:02\n' > "$_g/functions/ncm.network/host_addr"
printf 'usb0\n' > "$_g/functions/ncm.network/ifname"
printf '3\n' > "$_g/functions/uac2.audio/c_chmask"
printf '3\n' > "$_g/functions/uac2.audio/p_chmask"
printf '44100\n' > "$_g/functions/uac2.audio/c_srate"
printf '44100\n' > "$_g/functions/uac2.audio/p_srate"
printf '2\n' > "$_g/functions/uac2.audio/c_ssize"
printf '2\n' > "$_g/functions/uac2.audio/p_ssize"
printf '1\n' > "$_g/functions/midi.midi/in_ports"
printf '1\n' > "$_g/functions/midi.midi/out_ports"
printf ' 0 [Sample ]: USB-Audio\n' > "$FAKE/proc/asound/cards"
printf '/dev/mmcblk0p1 /card exfat rw 0 0\n' > "$FAKE/proc/mounts"
# Stub tools so capture output is deterministic on any host.
for tool in ps systemctl ip; do
  printf '#!/bin/sh\necho "stub-%s output"\n' "$tool" > "$TMP/stubbin/$tool"
  chmod +x "$TMP/stubbin/$tool"
done
printf '#!/bin/sh\necho "    Build ID: abc123fake"\n' > "$TMP/stubbin/readelf"
chmod +x "$TMP/stubbin/readelf"
if PATH="$TMP/stubbin:$PATH" WINGMAN_CAPTURE_WAIT_SECONDS=0 \
    wm_capture_identity "$TMP/capmod" "$FAKE"; then r=ok; else r=bad; fi
check "capture succeeds on fake root" ok "$r"
cap=$(cat "$TMP/capmod/logs/capture.txt")
want_hash=$(head -c 4096 "$FAKE/usr/bin/MPC Sample" | sha256sum | awk '{print $1}')
for needle in "=== WingmanQOL capture v2 ===" "--- date" "--- uname" \
    "ID=fakeos" "stock-process-seen no waited=0s limit=0s" \
    "stub-ps output" "MPC Sample" "akai-helper" \
    "size-mtime $FAKE/usr/bin/MPC Sample size=18" \
    "first4096-bytes $FAKE/usr/bin/MPC Sample 18" \
    "$want_hash" "Build ID: abc123fake" \
    "--- unit file ac50.service" "ExecStart=/usr/bin/MPC Sample" \
    "--- unit file az0x-usb-gadget@.service" "az0x-usb-gadget %i" \
    "gadget-attr $_g/UDC = fcc00000.usb" \
    "ncm.network/dev_addr = 02:00:00:00:00:01" \
    "ncm.network/host_addr = 02:00:00:00:00:02" \
    "ncm.network/ifname = usb0" \
    "uac2.audio/c_chmask = 3" "uac2.audio/p_chmask = 3" \
    "uac2.audio/c_srate = 44100" "uac2.audio/p_srate = 44100" \
    "midi.midi/in_ports = 1" "midi.midi/out_ports = 1" \
    "stub-ip output" "USB-Audio" "mmcblk0p1" \
    "--- capture done"; do
  case "$cap" in
    *"$needle"*) r=yes ;;
    *) r=no ;;
  esac
  check "capture contains: $needle" yes "$r"
done
case "$cap" in
  *"unrelated-tool"*) r=yes ;;
  *) r=no ;;
esac
check "capture skips unrelated /usr/bin files" no "$r"
# Capture writes only capture.txt inside the mod folder.
written=$(find "$TMP/capmod" -type f | sort)
check "capture writes only logs/capture.txt" \
  "$TMP/capmod/logs/capture.txt" "$written"
# Capture failure (logs path blocked) returns non-zero, never hangs.
mkdir -p "$TMP/blockedmod"
printf 'x' > "$TMP/blockedmod/logs"
if WINGMAN_CAPTURE_WAIT_SECONDS=0 wm_capture_identity "$TMP/blockedmod" "$FAKE" 2>/dev/null; then r=ok; else r=bad; fi
check "blocked capture returns non-zero" bad "$r"
# Supervisor integration: dry-run Yes boot writes capture, still stock.
out=$(WINGMAN_CARD_ROOT="$TMP/card" WINGMAN_DRY_RUN=1 \
  WINGMAN_CAPTURE_ROOT="$FAKE" \
  sh "$TMP/card/WingmanQOL/scripts/supervisor.sh" 2>&1)
case "$out" in
  *"dry-run"*) r=yes ;;
  *) r=no ;;
esac
check "supervisor dry-run still falls back after capture" yes "$r"
if [ -s "$TMP/card/WingmanQOL/logs/capture.txt" ]; then r=yes; else r=no; fi
check "supervisor Yes boot writes logs/capture.txt" yes "$r"

# Space-in-path hash via dd; empty file must not pin as empty hash.
check "stock hash handles space in path" "$want_hash" \
  "$(wm_stock_binary_hash "$FAKE/usr/bin/MPC Sample")"
: > "$TMP/empty-binary"
if wm_stock_binary_hash "$TMP/empty-binary" >/dev/null 2>&1; then r=ok; else r=bad; fi
check "empty binary hash fails instead of empty-input hash" bad "$r"

# Wait loop: stock process appears on the second ps poll.
mkdir -p "$TMP/capmod2/logs"
cat > "$TMP/stubbin/ps" <<EOF
#!/bin/sh
n=\$(cat "$TMP/ps-count" 2>/dev/null || echo 0)
n=\$(( n + 1 ))
echo "\$n" > "$TMP/ps-count"
if [ "\$n" -ge 2 ]; then
  echo "  500 root 1000 S /usr/bin/MPC Sample"
else
  echo "  111 root 1000 S @usr/bin/az0x-splash normal"
fi
EOF
chmod +x "$TMP/stubbin/ps"
if PATH="$TMP/stubbin:$PATH" WINGMAN_CAPTURE_WAIT_SECONDS=5 \
    WINGMAN_CAPTURE_POLL_SECONDS=1 \
    wm_capture_identity "$TMP/capmod2" "$FAKE"; then r=ok; else r=bad; fi
check "capture with wait succeeds" ok "$r"
cap2=$(cat "$TMP/capmod2/logs/capture.txt")
case "$cap2" in
  *"stock-process-seen yes waited=1s limit=5s"*) r=yes ;;
  *) r=no ;;
esac
check "wait loop sees stock process after 1s" yes "$r"
# Wait loop caps out when stock never appears (ps back to no-stock).
printf '#!/bin/sh\necho "stub-ps output"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/ps"
mkdir -p "$TMP/capmod3/logs"
start=$(date +%s)
PATH="$TMP/stubbin:$PATH" WINGMAN_CAPTURE_WAIT_SECONDS=2 \
  WINGMAN_CAPTURE_POLL_SECONDS=1 \
  wm_capture_identity "$TMP/capmod3" "$FAKE"
elapsed=$(( $(date +%s) - start ))
cap3=$(cat "$TMP/capmod3/logs/capture.txt")
case "$cap3" in
  *"stock-process-seen no waited=2s limit=2s"*) r=yes ;;
  *) r=no ;;
esac
check "wait loop records not-seen at cap" yes "$r"
if [ "$elapsed" -lt 10 ]; then r=yes; else r=no; fi
check "wait loop does not block indefinitely" yes "$r"

# Stock relaunch: stub systemctl records start; ps stub shows stock.
mkdir -p "$TMP/relmod/logs" "$TMP/stubbin"
cat > "$TMP/stubbin/systemctl" <<EOF
#!/bin/sh
echo "\$@" >> "$TMP/systemctl.log"
exit 0
EOF
printf '#!/bin/sh\necho "  500 root 1000 S /usr/bin/MPC Sample"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/systemctl" "$TMP/stubbin/ps"
if PATH="$TMP/stubbin:$PATH" wm_relaunch_stock "$TMP/relmod" ac50.service /nope/launch-ac50 3; then r=ok; else r=bad; fi
check "relaunch via systemctl succeeds" ok "$r"
check "systemctl start ac50.service called" "start ac50.service" "$(cat "$TMP/systemctl.log")"
case "$(cat "$TMP/relmod/logs/supervisor.log")" in
  *"stock process seen"*) r=yes ;; *) r=no ;;
esac
check "relaunch logs stock process proof" yes "$r"
# Fallback launcher when systemctl fails.
printf '#!/bin/sh\nexit 1\n' > "$TMP/stubbin/systemctl"
printf '#!/bin/sh\necho launched >> "%s/launcher.log"\n' "$TMP" > "$TMP/launch-ac50"
chmod +x "$TMP/stubbin/systemctl" "$TMP/launch-ac50"
if PATH="$TMP/stubbin:$PATH" wm_relaunch_stock "$TMP/relmod" ac50.service "$TMP/launch-ac50" 3; then r=ok; else r=bad; fi
check "relaunch fallback launcher succeeds" ok "$r"
check "fallback launcher ran" "launched" "$(cat "$TMP/launcher.log")"
# Full supervisor non-dry: unknown firmware still relaunches stock.
printf '#!/bin/sh\necho "$@" >> "%s/systemctl2.log"\nexit 0\n' "$TMP" > "$TMP/stubbin/systemctl"
chmod +x "$TMP/stubbin/systemctl"
mkdir -p "$TMP/card2/WingmanQOL/scripts" "$TMP/card2/WingmanQOL/logs"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" "$TMP/card2/WingmanQOL/scripts/"
printf 'STOCK_APP="%s/nope/MPC Sample"\nSTOCK_WAIT_SECONDS=3\nCAPTURE_WAIT_SECONDS=0\n' "$TMP" > "$TMP/card2/WingmanQOL/supervisor.conf"
printf 'overlay.badge=false\n' > "$TMP/card2/WingmanQOL/settings.conf"
PATH="$TMP/stubbin:$PATH" WINGMAN_CARD_ROOT="$TMP/card2" WINGMAN_CAPTURE_ROOT="$FAKE" \
  sh "$TMP/card2/WingmanQOL/scripts/supervisor.sh"
check "unknown firmware still relaunches stock" "start ac50.service" "$(tail -1 "$TMP/systemctl2.log")"
case "$(cat "$TMP/card2/WingmanQOL/logs/supervisor.log")" in
  *"overlay badge false"*"stock process seen"*) r=yes ;; *) r=no ;;
esac
check "badge log + stock proof in supervisor log" yes "$r"


# Helper capture preload decision: default on, off switches, fallback.
mkdir -p "$TMP/helpmod/logs"
printf 'helper-bytes' > "$TMP/helpmod/libwingman-helper.so"
printf 'helper.enabled=false\nhelper.synthetic_b2=false\n' > "$TMP/helpmod/settings.conf"
check "capture preload defaults on with preserved old settings" yes \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 yes)"
check "capture preload off on wrong firmware" no \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.3.0.12 yes)"
check "capture preload off when pins fail" no \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 no)"
printf 'helper.capture=false\n' > "$TMP/helpmod/settings.conf"
check "capture off switch in settings" no \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 yes)"
printf 'helper.preload=false\n' > "$TMP/helpmod/settings.conf"
check "preload off switch in settings" no \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 yes)"
printf 'helper.capture=true\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helpmod/helper.off"
check "helper.off file is an off switch" no \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 yes)"
rm "$TMP/helpmod/helper.off"
check "capture on again after off file removed" yes \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 yes)"
rm "$TMP/helpmod/libwingman-helper.so"
check "missing helper library falls back plain" no \
  "$(wm_helper_should_preload "$TMP/helpmod" 1.4.0.8 yes)"
printf 'helper-bytes' > "$TMP/helpmod/libwingman-helper.so"
# Prepare copies to the tmp preload path; rotate keeps one previous.
check "prepare preload copies helper" "$TMP/preload.so" \
  "$(WINGMAN_HELPER_TMP_PATH="$TMP/preload.so" wm_prepare_helper_preload "$TMP/helpmod")"
check "prepared preload content matches" "helper-bytes" "$(cat "$TMP/preload.so")"
printf 'old capture\n' > "$TMP/helpmod/logs/surface-capture.log"
wm_rotate_capture_log "$TMP/helpmod"
if [ ! -f "$TMP/helpmod/logs/surface-capture.log" ] && \
   [ "$(cat "$TMP/helpmod/logs/surface-capture.log.prev")" = "old capture" ]; then r=yes; else r=no; fi
check "capture log rotates to .prev" yes "$r"
# Surface resolved by name, never assumed card number (13 Dec
# 2026 flip: External MIDI card 0, Control Surface card 1).
mkdir -p "$TMP/cardsroot/proc/asound"
cat > "$TMP/cardsroot/proc/asound/cards" <<'CARDS'
 0 [ExternalMIDI   ]: SerialMIDI - External MIDI at serial1
                      External MIDI at serial1
 1 [ControlSurfac ]: SerialMIDI - Control Surface at serial0
                      Control Surface at serial0
 4 [Sample         ]: USB-Audio - MPC Sample
CARDS
check "surface resolves to card 1 by name" "/dev/snd/midiC1D0" \
  "$(wm_resolve_surface_path "$TMP/cardsroot")"
cat > "$TMP/cardsroot/proc/asound/cards" <<'CARDS'
 0 [ControlSurfac ]: SerialMIDI - Control Surface at serial0
 1 [ExternalMIDI   ]: SerialMIDI - External MIDI at serial1
CARDS
check "surface resolves to card 0 when listed first" "/dev/snd/midiC0D0" \
  "$(wm_resolve_surface_path "$TMP/cardsroot")"
printf ' 0 [ExternalMIDI   ]: SerialMIDI - External MIDI at serial1\n' \
  > "$TMP/cardsroot/proc/asound/cards"
if wm_resolve_surface_path "$TMP/cardsroot" >/dev/null 2>&1; then r=ok; else r=bad; fi
check "no Control Surface listed fails closed" bad "$r"
if wm_resolve_surface_path "$TMP/no-cards-root" >/dev/null 2>&1; then r=ok; else r=bad; fi
check "missing cards file fails closed" bad "$r"
# Relaunch with helper: env set (synthetic forced off), start, env unset.
cat > "$TMP/stubbin/systemctl" <<EOF
#!/bin/sh
echo "\$@" >> "$TMP/helper-systemctl.log"
exit 0
EOF
printf '#!/bin/sh\necho "  500 root 1000 S /usr/bin/MPC Sample"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/systemctl" "$TMP/stubbin/ps"
: > "$TMP/helper-systemctl.log"
if PATH="$TMP/stubbin:$PATH" wm_relaunch_stock_with_helper "$TMP/helpmod" \
    ac50.service /nope/launch-ac50 3 "$TMP/preload.so" \
    "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123; then r=ok; else r=bad; fi
check "relaunch with helper capture succeeds" ok "$r"
hlog=$(cat "$TMP/helper-systemctl.log")
case "$hlog" in *"set-environment LD_PRELOAD=$TMP/preload.so"*) r=yes ;; *) r=no ;; esac
check "manager env sets LD_PRELOAD" yes "$r"
case "$hlog" in *"WINGMAN_HELPER_CAPTURE=1"*) r=yes ;; *) r=no ;; esac
check "manager env turns capture on" yes "$r"
case "$hlog" in *"WINGMAN_HELPER_ENABLE=0"*"WINGMAN_HELPER_SYNTH_B2=0"*) r=yes ;; *) r=no ;; esac
check "manager env forces synthetic off" yes "$r"
case "$hlog" in *"WINGMAN_HELPER_SURFACE_PATH="*) r=yes ;; *) r=no ;; esac
check "manager env carries name-resolved surface path" yes "$r"
case "$hlog" in *"WINGMAN_HELPER_SURFACE_PATH=/dev/snd/midiC0D0"*) r=yes ;; *) r=no ;; esac
# On a host whose own cards file lists no Control Surface the
# supervisor must pass auto, never a guessed card 0.
if [ -f /proc/asound/cards ] && grep -q 'Control Surface' /proc/asound/cards; then r=skip; fi
check "supervisor never guesses midiC0D0" no "$r"
case "$hlog" in *"start ac50.service"*"unset-environment LD_PRELOAD"*) r=yes ;; *) r=no ;; esac
check "stock started then manager env unset" yes "$r"
# Synthetic B2 armed only by explicit settings with measured note.
printf 'helper.enabled=true\nhelper.synthetic_b2=true\nhelper.b2_note=13\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-systemctl.log"
PATH="$TMP/stubbin:$PATH" wm_relaunch_stock_with_helper "$TMP/helpmod" \
    ac50.service /nope/launch-ac50 3 "$TMP/preload.so" \
    "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
hlog=$(cat "$TMP/helper-systemctl.log")
case "$hlog" in *"WINGMAN_HELPER_ENABLE=1"*"WINGMAN_HELPER_SYNTH_B2=1"*"WINGMAN_HELPER_B2_NOTE=13"*"WINGMAN_HELPER_B2_CHANNEL=0"*"WINGMAN_HELPER_TRIGGER_PATH=/tmp/wingman-helper-trigger"*) r=yes ;; *) r=no ;; esac
check "armed settings pass synthetic B2 env note 13 ch1 trigger" yes "$r"
# Arming regression 13 Dec 2026: preserved settings with earlier
# false/empty helper lines, corrected true/true/13 appended below,
# CRLF line endings from PC-side edit, spaces around '='. Parser
# must take last occurrence and strip CR, or B2 never arms while
# the file visibly shows true/true/13.
printf 'helper.enabled=false\r\nhelper.synthetic_b2=false\r\nhelper.b2_note=\r\nhelper.enabled = true \r\nhelper.synthetic_b2=true\r\nhelper.b2_note=13\r\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-systemctl.log"
PATH="$TMP/stubbin:$PATH" wm_relaunch_stock_with_helper "$TMP/helpmod" \
    ac50.service /nope/launch-ac50 3 "$TMP/preload.so" \
    "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
hlog=$(cat "$TMP/helper-systemctl.log")
case "$hlog" in *"WINGMAN_HELPER_ENABLE=1"*"WINGMAN_HELPER_SYNTH_B2=1"*) r=yes ;; *) r=no ;; esac
check "duplicate CRLF armed settings pass synthetic B2 env" yes "$r"
printf 'helper.enabled=true\nhelper.synthetic_b2=true\nhelper.b2_note=42\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-systemctl.log"
PATH="$TMP/stubbin:$PATH" wm_relaunch_stock_with_helper "$TMP/helpmod" \
    ac50.service /nope/launch-ac50 3 "$TMP/preload.so" \
    "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
hlog=$(cat "$TMP/helper-systemctl.log")
case "$hlog" in *"WINGMAN_HELPER_SYNTH_B2=0"*) r=yes ;; *) r=no ;; esac
check "wrong b2_note in settings forces synthetic off" yes "$r"
# set-environment failure: no start attempted, caller falls back plain.
cat > "$TMP/stubbin/systemctl" <<EOF
#!/bin/sh
echo "\$@" >> "$TMP/helper-systemctl2.log"
case "\$1" in set-environment) exit 1 ;; *) exit 0 ;; esac
EOF
chmod +x "$TMP/stubbin/systemctl"
: > "$TMP/helper-systemctl2.log"
if PATH="$TMP/stubbin:$PATH" wm_relaunch_stock_with_helper "$TMP/helpmod" \
    ac50.service /nope/launch-ac50 3 "$TMP/preload.so" \
    "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123; then r=ok; else r=bad; fi
check "set-environment failure returns fallback" bad "$r"
case "$(cat "$TMP/helper-systemctl2.log")" in *"start ac50.service"*) r=yes ;; *) r=no ;; esac
check "no stock start after set-environment failure" no "$r"
# Stock never appears with helper: rc 3 so caller stops + plain fallback.
printf '#!/bin/sh\nexit 0\n' > "$TMP/stubbin/systemctl"
printf '#!/bin/sh\necho "stub-ps output"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/systemctl" "$TMP/stubbin/ps"
PATH="$TMP/stubbin:$PATH" wm_relaunch_stock_with_helper "$TMP/helpmod" \
  ac50.service /nope/launch-ac50 1 "$TMP/preload.so" \
  "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123
check "stock not seen with helper returns 3" 3 "$?"

# Reference-mod alignment: stage /run, firmware select, direct loop fallback.
mkdir -p "$TMP/alignmod/scripts" "$TMP/alignmod/logs"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" "$TMP/alignmod/scripts/"
check "stage supervisor to run dir" "$TMP/run/supervisor.sh" "$(wm_stage_supervisor "$TMP/alignmod" "$TMP/run")"
printf 'h1408' > "$TMP/alignmod/libwingman-helper-1408.so"
printf 'helper.enabled=true\nhelper.synthetic_b2=true\nhelper.b2_note=13\n' > "$TMP/alignmod/settings.conf"
check "firmware selects 1408 helper" "$TMP/alignmod/libwingman-helper-1408.so" "$(wm_select_helper_library "$TMP/alignmod" 1.4.0.8)"
if wm_select_helper_library "$TMP/alignmod" 1.3.0.12 >/dev/null 2>&1; then r=ok; else r=bad; fi
check "unknown firmware selects no helper" bad "$r"
cat > "$TMP/stubbin/systemctl" <<EOF
#!/bin/sh
echo "\$@" >> "$TMP/align-systemctl.log"
exit 0
EOF
printf '#!/bin/sh\necho "stub-ps output"\n' > "$TMP/stubbin/ps"
cat > "$TMP/fake-stock" <<EOF
#!/bin/sh
echo "launch preload=\$LD_PRELOAD synth=\$WINGMAN_HELPER_SYNTH_B2 note=\$WINGMAN_HELPER_B2_NOTE" >> "$TMP/align-launch.log"
exit 7
EOF
chmod +x "$TMP/stubbin/systemctl" "$TMP/stubbin/ps" "$TMP/fake-stock"
: > "$TMP/align-systemctl.log"; : > "$TMP/align-launch.log"
# ps stub shows no stock for stop-wait, then fallback relaunch wait
# would spin: use wait 1 and accept fallback rc, loop must end.
PATH="$TMP/stubbin:$PATH" WINGMAN_SHORT_RUN_SECONDS=120 \
  wm_supervise_stock_loop "$TMP/alignmod" ac50.service "$TMP/fake-stock" /nope/app 1 "$TMP/preload.so" "$TMP/alignmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
check "direct launch ran twice before fallback" 2 "$(wc -l < "$TMP/align-launch.log" | tr -d ' ')"
case "$(cat "$TMP/align-launch.log")" in *"preload=$TMP/preload.so synth=1 note=13"*) r=yes ;; *) r=no ;; esac
check "direct launch env preload synth note13" yes "$r"
case "$(cat "$TMP/align-systemctl.log")" in *"stop ac50.service"*"start ac50.service"*) r=yes ;; *) r=no ;; esac
check "stop stock then plain fallback start" yes "$r"
check "crash log two exits" 2 "$(grep -c 'exit rc=7' "$TMP/alignmod/logs/last-exit.log")"
case "$(cat "$TMP/alignmod/logs/supervisor.log")" in *"two short runs fallback"*) r=yes ;; *) r=no ;; esac
check "fallback logged" yes "$r"

if [ "$failures" -gt 0 ]; then
  echo "$failures supervisor test failures"
  exit 1
fi
echo "supervisor tests passed"
