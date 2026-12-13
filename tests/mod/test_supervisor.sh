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

# Plain stock own launch: bare binary, setarch -R, no preload.
mkdir -p "$TMP/relmod/logs" "$TMP/stubbin"
cat > "$TMP/stubbin/setarch" <<EOF
#!/bin/sh
echo "setarch \$@" >> "$TMP/setarch.log"
[ "\$1" = "-R" ] && shift
[ "\$1" = "--" ] && shift
exec "\$@"
EOF
cat > "$TMP/fake-plain-stock" <<EOF
#!/bin/sh
echo "plain preload=[\${LD_PRELOAD:-}] synth=[\${WINGMAN_HELPER_SYNTH_B2:-}]" >> "$TMP/plain-launch.log"
exit 3
EOF
chmod +x "$TMP/stubbin/setarch" "$TMP/fake-plain-stock"
: > "$TMP/setarch.log"; : > "$TMP/plain-launch.log"
LD_PRELOAD=/should/not/leak WINGMAN_SETARCH="$TMP/stubbin/setarch" \
  wm_launch_stock_plain "$TMP/relmod" "$TMP/fake-plain-stock"
check "plain own launch returns stock rc" 3 "$?"
check "plain launch uses setarch -R bare binary" \
  "setarch -R -- $TMP/fake-plain-stock" "$(cat "$TMP/setarch.log")"
check "plain launch has no preload/helper env" \
  "plain preload=[] synth=[]" "$(cat "$TMP/plain-launch.log")"
# Full supervisor non-dry: unknown firmware own-launches plain stock.
cat > "$TMP/stubbin/systemctl" <<EOF
#!/bin/sh
echo "\$@" >> "$TMP/systemctl2.log"
exit 0
EOF
printf '#!/bin/sh\necho "stub-ps output"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/systemctl" "$TMP/stubbin/ps"
mkdir -p "$TMP/card2/WingmanQOL/scripts" "$TMP/card2/WingmanQOL/logs"
cp "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/supervisor-lib.sh" "$TMP/card2/WingmanQOL/scripts/"
printf 'STOCK_APP="%s/fake-plain-stock"\nSTOCK_WAIT_SECONDS=3\nCAPTURE_WAIT_SECONDS=0\n' "$TMP" > "$TMP/card2/WingmanQOL/supervisor.conf"
printf 'overlay.badge=false\n' > "$TMP/card2/WingmanQOL/settings.conf"
: > "$TMP/plain-launch.log"
PATH="$TMP/stubbin:$PATH" WINGMAN_CARD_ROOT="$TMP/card2" WINGMAN_CAPTURE_ROOT="$FAKE" \
  WINGMAN_SETARCH="$TMP/stubbin/setarch" WINGMAN_PLAIN_RUN_LIMIT=1 \
  sh "$TMP/card2/WingmanQOL/scripts/supervisor.sh"
check "unknown firmware own-launches plain stock once" 1 \
  "$(wc -l < "$TMP/plain-launch.log" | tr -d ' ')"
case "$(cat "$TMP/card2/WingmanQOL/logs/supervisor.log")" in
  *"overlay badge false"*"plain stock own launch"*) r=yes ;; *) r=no ;;
esac
check "badge log + plain own launch in supervisor log" yes "$r"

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
# Direct helper launch: bare binary, setarch -R, measured B2 env.
mkdir -p "$TMP/helpmod/logs"
printf 'helper-bytes' > "$TMP/helpmod/libwingman-helper.so"
cat > "$TMP/fake-helper-stock" <<EOF
#!/bin/sh
echo "helper preload=\$LD_PRELOAD synth=\$WINGMAN_HELPER_SYNTH_B2 note=\$WINGMAN_HELPER_B2_NOTE surface=\$WINGMAN_HELPER_SURFACE_PATH" >> "$TMP/helper-launch.log"
exit 0
EOF
chmod +x "$TMP/fake-helper-stock"
printf 'helper.enabled=false\nhelper.synthetic_b2=false\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-launch.log"; : > "$TMP/setarch.log"
WINGMAN_SETARCH="$TMP/stubbin/setarch" wm_launch_stock_direct "$TMP/helpmod" \
  "$TMP/fake-helper-stock" "$TMP/preload.so" \
  "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123
check "direct launch uses setarch -R bare binary" \
  "setarch -R -- $TMP/fake-helper-stock" "$(cat "$TMP/setarch.log")"
case "$(cat "$TMP/helper-launch.log")" in
  *"preload=$TMP/preload.so synth=0 note=13 surface="*) r=yes ;; *) r=no ;;
esac
check "direct launch env preload, synthetic off by default" yes "$r"
case "$(cat "$TMP/helper-launch.log")" in
  *"surface=/dev/snd/midiC0D0"*) r=yes ;; *) r=no ;;
esac
if [ -f /proc/asound/cards ] && grep -q 'Control Surface' /proc/asound/cards; then r=skip; fi
check "supervisor never guesses midiC0D0" no "$r"
# Synthetic B2 armed only by explicit settings with measured note.
printf 'helper.enabled=true\nhelper.synthetic_b2=true\nhelper.b2_note=13\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-launch.log"
WINGMAN_SETARCH="$TMP/stubbin/setarch" wm_launch_stock_direct "$TMP/helpmod" \
  "$TMP/fake-helper-stock" "$TMP/preload.so" \
  "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
case "$(cat "$TMP/helper-launch.log")" in *"synth=1 note=13"*) r=yes ;; *) r=no ;; esac
check "armed settings pass synthetic B2 env note 13" yes "$r"
# Arming regression 13 Dec 2026: duplicate lines, CRLF, spaces.
printf 'helper.enabled=false\r\nhelper.synthetic_b2=false\r\nhelper.b2_note=\r\nhelper.enabled = true \r\nhelper.synthetic_b2=true\r\nhelper.b2_note=13\r\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-launch.log"
WINGMAN_SETARCH="$TMP/stubbin/setarch" wm_launch_stock_direct "$TMP/helpmod" \
  "$TMP/fake-helper-stock" "$TMP/preload.so" \
  "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
case "$(cat "$TMP/helper-launch.log")" in *"synth=1"*) r=yes ;; *) r=no ;; esac
check "duplicate CRLF armed settings pass synthetic B2 env" yes "$r"
printf 'helper.enabled=true\nhelper.synthetic_b2=true\nhelper.b2_note=42\n' > "$TMP/helpmod/settings.conf"
: > "$TMP/helper-launch.log"
WINGMAN_SETARCH="$TMP/stubbin/setarch" wm_launch_stock_direct "$TMP/helpmod" \
  "$TMP/fake-helper-stock" "$TMP/preload.so" \
  "$TMP/helpmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
case "$(cat "$TMP/helper-launch.log")" in *"synth=0"*) r=yes ;; *) r=no ;; esac
check "wrong b2_note in settings forces synthetic off" yes "$r"
# Splash via stock splash control, bounded.
printf 'png-bytes' > "$TMP/helpmod/wingman-splash.png"
cat > "$TMP/stubbin/az0x-splashctl" <<EOF
#!/bin/sh
echo "\$@" >> "$TMP/splashctl.log"
exit 0
EOF
chmod +x "$TMP/stubbin/az0x-splashctl"
: > "$TMP/splashctl.log"
WINGMAN_SPLASH_FORCE=1 WINGMAN_SPLASH_TIMEOUT_SECONDS=1 WINGMAN_SPLASH_CTL="$TMP/stubbin/az0x-splashctl" \
  wm_show_splash "$TMP/helpmod"
check "splash shown via az0x-splashctl" \
  "show-image --drop --wait $TMP/helpmod/wingman-splash.png" \
  "$(cat "$TMP/splashctl.log")"
# Temp decoy protection: move stock temp, install decoy, fail-closed.
mkdir -p "$TMP/tempmod/logs" "$TMP/data/TempProjects/Temp-Project_[ProjectData]"
printf 'real-temp' > "$TMP/data/TempProjects/Temp-Project.xpj"
printf 'sample' > "$TMP/data/TempProjects/Temp-Project_[ProjectData]/a.wav"
if WINGMAN_STOCK_TEMP_DIR="$TMP/data/TempProjects" \
   WINGMAN_OUR_TEMP_DIR="$TMP/data/WingmanQOLTemps" \
   wm_protect_temp_project "$TMP/tempmod"; then r=ok; else r=bad; fi
check "missing decoy fails closed" bad "$r"
check "missing decoy leaves stock temp untouched" "real-temp" \
  "$(cat "$TMP/data/TempProjects/Temp-Project.xpj")"
printf 'decoy-project' > "$TMP/tempmod/wingman-decoy.xpj"
WINGMAN_STOCK_TEMP_DIR="$TMP/data/TempProjects" \
WINGMAN_OUR_TEMP_DIR="$TMP/data/WingmanQOLTemps" \
  wm_protect_temp_project "$TMP/tempmod"
check "stock temp moved to WingmanQOLTemps" "real-temp" \
  "$(cat "$TMP/data/WingmanQOLTemps/Temp-Project.xpj")"
check "decoy installed in stock temp place" "decoy-project" \
  "$(cat "$TMP/data/TempProjects/Temp-Project.xpj")"
if [ -d "$TMP/data/TempProjects/Temp-Project_[ProjectData]" ]; then r=yes; else r=no; fi
check "decoy project data folder created" yes "$r"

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
PATH="$TMP/stubbin:$PATH" WINGMAN_SHORT_RUN_SECONDS=120 WINGMAN_SETARCH="$TMP/stubbin/setarch" WINGMAN_PLAIN_RUN_LIMIT=1 \
  wm_supervise_stock_loop "$TMP/alignmod" ac50.service "$TMP/fake-stock" 1 "$TMP/preload.so" "$TMP/alignmod/logs/surface-capture.log" 1.4.0.8 abc123 >/dev/null 2>&1
check "direct launch twice then plain own-launch fallback" 3 "$(wc -l < "$TMP/align-launch.log" | tr -d ' ')"
case "$(cat "$TMP/align-launch.log")" in *"preload=$TMP/preload.so synth=1 note=13"*) r=yes ;; *) r=no ;; esac
check "direct launch env preload synth note13" yes "$r"
case "$(cat "$TMP/align-systemctl.log")" in *"stop ac50.service"*) case "$(cat "$TMP/align-systemctl.log")" in *"start ac50.service"*) r=no ;; *) r=yes ;; esac ;; *) r=no ;; esac
check "stop stock service, no systemctl fallback start" yes "$r"
check "crash log two exits" 2 "$(grep -c ' exit rc=7 ' "$TMP/alignmod/logs/last-exit.log")"
case "$(cat "$TMP/alignmod/logs/supervisor.log")" in *"two short runs fallback"*) r=yes ;; *) r=no ;; esac
check "fallback logged" yes "$r"


# Gadget MAC stability 0.9.2: Reference-mod scheme bind-mount early
# once, verify identities, fallback stock scheme.
check "valid fixed MAC accepted" ok \
  "$(wm_valid_mac 02:57:51:4d:50:43 && echo ok || echo bad)"
check "factory MAC refused" bad \
  "$(wm_valid_mac 00:57:51:4d:50:43 && echo ok || echo bad)"
check "multicast MAC refused" bad \
  "$(wm_valid_mac 03:57:51:4d:50:43 && echo ok || echo bad)"
mkdir -p "$TMP/gadgetmod/logs" "$TMP/gadgetroot/ac50/functions/ncm.network" \
  "$TMP/schemedir" "$TMP/gadgetrun"
printf 'de:ec:09:bd:91:96\n' > "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr"
printf 'ca:9b:f4:58:25:d2\n' > "$TMP/gadgetroot/ac50/functions/ncm.network/host_addr"
printf 'usb0\n' > "$TMP/gadgetroot/ac50/functions/ncm.network/ifname"
cat > "$TMP/schemedir/ac50.scheme" <<'SCHEME'
# stock scheme fixture
ncm.dev_addr=de:ec:09:bd:91:96
host_addr=ca:9b:f4:58:25:d2
p_chmask=3
SCHEME
cp "$TMP/schemedir/ac50.scheme" "$TMP/scheme-stock-backup"
printf 'usb.fixed_mac=true\nusb.dev_addr=02:57:51:4d:50:43\n' \
  > "$TMP/gadgetmod/settings.conf"
# Patch formats.
printf '"dev_addr": "de:ec:09:bd:91:96",\n' > "$TMP/scheme-json"
wm_patch_scheme_dev_addr "$TMP/scheme-json" "$TMP/scheme-json.out" 02:57:51:4d:50:43
case "$(cat "$TMP/scheme-json.out")" in *'"dev_addr": "02:57:51:4d:50:43"'*) r=yes ;; *) r=no ;; esac
check "patch JSON dev_addr format" yes "$r"
printf 'host_addr=ca:9b:f4:58:25:d2\n' > "$TMP/scheme-hostonly"
wm_patch_scheme_dev_addr "$TMP/scheme-hostonly" "$TMP/scheme-hostonly.out" 02:57:51:4d:50:43
case "$(cat "$TMP/scheme-hostonly.out")" in *"dev_addr=02:57:51:4d:50:43"*) r=yes ;; *) r=no ;; esac
check "insert dev_addr after host_addr anchor" yes "$r"
printf 'p_chmask=3\n' > "$TMP/scheme-noanchor"
if wm_patch_scheme_dev_addr "$TMP/scheme-noanchor" "$TMP/scheme-noanchor.out" 02:57:51:4d:50:43; then r=ok; else r=bad; fi
check "no anchor scheme fails closed" bad "$r"
# Stubs: mount bind copies modified over stock (backup first),
# umount restores stock, systemctl restart applies scheme
# dev_addr to configfs like the gadget service would.
cat > "$TMP/stubbin/gmount" <<EOF
#!/bin/sh
echo "mount \$@" >> "$TMP/gadget-mount.log"
cp "$TMP/schemedir/ac50.scheme" "$TMP/scheme-pre-bind"
cp "\$2" "\$3"
EOF
cat > "$TMP/stubbin/gumount" <<EOF
#!/bin/sh
echo "umount \$@" >> "$TMP/gadget-mount.log"
cp "$TMP/scheme-pre-bind" "\$1"
EOF
cat > "$TMP/stubbin/gadget-systemctl" <<EOF
#!/bin/sh
echo "systemctl \$@" >> "$TMP/gadget-systemctl.log"
mac=\$(sed -n 's/.*dev_addr=//p' "$TMP/schemedir/ac50.scheme" | head -1)
printf '%s\n' "\$mac" > "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr"
EOF
printf '#!/bin/sh\necho "stub-ps output"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/gmount" "$TMP/stubbin/gumount" \
  "$TMP/stubbin/gadget-systemctl" "$TMP/stubbin/ps"
: > "$TMP/gadget-mount.log"; : > "$TMP/gadget-systemctl.log"
PATH="$TMP/stubbin:$PATH" WINGMAN_GADGET_ROOT="$TMP/gadgetroot" \
WINGMAN_GADGET_SCHEME="$TMP/schemedir/ac50.scheme" \
WINGMAN_RUN_DIR="$TMP/gadgetrun" WINGMAN_MOUNT_CMD="$TMP/stubbin/gmount" \
WINGMAN_UMOUNT_CMD="$TMP/stubbin/gumount" \
WINGMAN_SYSTEMCTL="$TMP/stubbin/gadget-systemctl" \
WINGMAN_GADGET_VERIFY_SECONDS=2 \
  wm_gadget_mac_stabilize "$TMP/gadgetmod"
check "gadget MAC stabilize succeeds" 0 "$?"
check "configfs dev_addr fixed after restart" "02:57:51:4d:50:43" \
  "$(cat "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr")"
check "host_addr preserved" "ca:9b:f4:58:25:d2" \
  "$(cat "$TMP/gadgetroot/ac50/functions/ncm.network/host_addr")"
check "gadget restarted once" 1 \
  "$(grep -c 'restart az0x-usb-gadget@ac50.service' "$TMP/gadget-systemctl.log")"
case "$(cat "$TMP/gadgetmod/logs/supervisor.log")" in
  *"identities before:"*"dev_addr=de:ec:09:bd:91:96"*"host_addr=ca:9b:f4:58:25:d2"*"identities after:"*"dev_addr=02:57:51:4d:50:43"*"verified"*) r=yes ;;
  *) r=no ;;
esac
check "identities before/after logged with fixed dev_addr" yes "$r"
# Once per boot: second call does not restart again.
PATH="$TMP/stubbin:$PATH" WINGMAN_GADGET_ROOT="$TMP/gadgetroot" \
WINGMAN_GADGET_SCHEME="$TMP/schemedir/ac50.scheme" \
WINGMAN_RUN_DIR="$TMP/gadgetrun" WINGMAN_MOUNT_CMD="$TMP/stubbin/gmount" \
WINGMAN_UMOUNT_CMD="$TMP/stubbin/gumount" \
WINGMAN_SYSTEMCTL="$TMP/stubbin/gadget-systemctl" \
  wm_gadget_mac_stabilize "$TMP/gadgetmod"
check "second call still one gadget restart" 1 \
  "$(grep -c 'restart' "$TMP/gadget-systemctl.log")"
# Failure fallback: gadget service applies wrong MAC, verify
# fails, unmount + restart returns stock scheme identities.
printf 'f2:20:2b:01:7d:96\n' > "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr"
cp "$TMP/scheme-stock-backup" "$TMP/schemedir/ac50.scheme"
rm -f "$TMP/gadgetrun/gadget-mac.done"
cat > "$TMP/stubbin/gadget-systemctl-bad" <<EOF
#!/bin/sh
echo "systemctl \$@" >> "$TMP/gadget-systemctl-bad.log"
# First restart (modified scheme) wedges with a random MAC;
# fallback restart (stock scheme restored) applies stock MAC.
if grep -q '02:57:51:4d:50:43' "$TMP/schemedir/ac50.scheme"; then
  printf 'aa:bb:cc:dd:ee:ff\n' > "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr"
else
  mac=\$(sed -n 's/.*dev_addr=//p' "$TMP/schemedir/ac50.scheme" | head -1)
  printf '%s\n' "\$mac" > "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr"
fi
EOF
chmod +x "$TMP/stubbin/gadget-systemctl-bad"
: > "$TMP/gadget-systemctl-bad.log"; : > "$TMP/gadget-mount.log"
PATH="$TMP/stubbin:$PATH" WINGMAN_GADGET_ROOT="$TMP/gadgetroot" \
WINGMAN_GADGET_SCHEME="$TMP/schemedir/ac50.scheme" \
WINGMAN_RUN_DIR="$TMP/gadgetrun" WINGMAN_MOUNT_CMD="$TMP/stubbin/gmount" \
WINGMAN_UMOUNT_CMD="$TMP/stubbin/gumount" \
WINGMAN_SYSTEMCTL="$TMP/stubbin/gadget-systemctl-bad" \
WINGMAN_GADGET_VERIFY_SECONDS=1 \
  wm_gadget_mac_stabilize "$TMP/gadgetmod" 2>/dev/null
if [ $? -ne 0 ]; then r=bad; else r=ok; fi
check "verify failure returns non-zero" bad "$r"
check "fallback restarts gadget twice total" 2 \
  "$(grep -c 'restart' "$TMP/gadget-systemctl-bad.log")"
case "$(cat "$TMP/gadget-mount.log")" in *"umount $TMP/schemedir/ac50.scheme"*) r=yes ;; *) r=no ;; esac
check "fallback unmounts modified scheme" yes "$r"
check "fallback restores stock scheme file" \
  "$(cat "$TMP/scheme-stock-backup")" "$(cat "$TMP/schemedir/ac50.scheme")"
check "fallback restores stock dev_addr" "de:ec:09:bd:91:96" \
  "$(cat "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr")"
case "$(cat "$TMP/gadgetmod/logs/supervisor.log")" in
  *"verify failed"*"stock scheme fallback done"*) r=yes ;; *) r=no ;;
esac
check "fallback logged" yes "$r"
# Refuse while stock app runs (Reference-mod method).
cat > "$TMP/stubbin/ps" <<'EOF'
#!/bin/sh
echo "  500 root 1000 S /usr/bin/MPC Sample"
EOF
chmod +x "$TMP/stubbin/ps"
printf 'f2:20:2b:01:7d:96\n' > "$TMP/gadgetroot/ac50/functions/ncm.network/dev_addr"
PATH="$TMP/stubbin:$PATH" WINGMAN_GADGET_ROOT="$TMP/gadgetroot" \
WINGMAN_GADGET_SCHEME="$TMP/schemedir/ac50.scheme" \
WINGMAN_RUN_DIR="$TMP/gadgetrun" \
  wm_gadget_mac_stabilize "$TMP/gadgetmod" 2>/dev/null
if [ $? -ne 0 ]; then r=bad; else r=ok; fi
check "refuses while stock app runs" bad "$r"
printf '#!/bin/sh\necho "stub-ps output"\n' > "$TMP/stubbin/ps"
chmod +x "$TMP/stubbin/ps"
# Missing scheme fails closed, stock untouched.
PATH="$TMP/stubbin:$PATH" WINGMAN_GADGET_ROOT="$TMP/gadgetroot" \
WINGMAN_GADGET_SCHEME="$TMP/schemedir/missing.scheme" \
WINGMAN_RUN_DIR="$TMP/gadgetrun" \
  wm_gadget_mac_stabilize "$TMP/gadgetmod" 2>/dev/null
if [ $? -ne 0 ]; then r=bad; else r=ok; fi
check "missing scheme fails closed" bad "$r"
case "$(cat "$TMP/gadgetmod/logs/supervisor.log")" in
  *"scheme not found"*"stock scheme fallback"*) r=yes ;; *) r=no ;;
esac
check "missing scheme fallback logged" yes "$r"
# Off switch.
printf 'usb.fixed_mac=false\n' > "$TMP/gadgetmod/settings.conf"
PATH="$TMP/stubbin:$PATH" WINGMAN_GADGET_ROOT="$TMP/gadgetroot" \
WINGMAN_RUN_DIR="$TMP/gadgetrun" wm_gadget_mac_stabilize "$TMP/gadgetmod"
check "usb.fixed_mac=false off switch" 0 "$?"


# Shipped independently authored decoy activates protection.
if [ -f "$ROOT/mod/assets/wingman-decoy.xpj" ]; then r=yes; else r=no; fi
check "shipped decoy asset exists" yes "$r"
python3 - "$ROOT/mod/assets/wingman-decoy.xpj" <<'PYEOF'
import gzip, json, sys
d = json.loads(gzip.decompress(open(sys.argv[1], 'rb').read()))
assert d["authoredBy"] == "WingmanQOL", d
assert d["firmware"] == "1.4.0.8", d
assert d["tracks"] == [] and d["sequences"] == [] and d["samples"] == [], d
PYEOF
check "shipped decoy is authored empty gzip JSON" 0 "$?"
mkdir -p "$TMP/decoymod/logs" "$TMP/data2/TempProjects/Temp-Project_[ProjectData]"
cp "$ROOT/mod/assets/wingman-decoy.xpj" "$TMP/decoymod/wingman-decoy.xpj"
printf 'real-temp-2' > "$TMP/data2/TempProjects/Temp-Project.xpj"
WINGMAN_STOCK_TEMP_DIR="$TMP/data2/TempProjects" \
WINGMAN_OUR_TEMP_DIR="$TMP/data2/WingmanQOLTemps" \
  wm_protect_temp_project "$TMP/decoymod"
check "protection activates with shipped decoy" 0 "$?"
check "real temp preserved aside" "real-temp-2" \
  "$(cat "$TMP/data2/WingmanQOLTemps/Temp-Project.xpj")"
cmp -s "$ROOT/mod/assets/wingman-decoy.xpj" \
  "$TMP/data2/TempProjects/Temp-Project.xpj" && r=yes || r=no
check "shipped decoy installed in stock temp place" yes "$r"

if [ "$failures" -gt 0 ]; then
  echo "$failures supervisor test failures"
  exit 1
fi
echo "supervisor tests passed"
