#!/bin/sh
# Helper capture smoke test (host): preload the helper into a
# small Python process that opens a fake surface file, writes
# and reads known bytes. Pass marks: bytes returned unchanged,
# capture log holds open/tx/rx/close hex lines, and with capture
# off no log is written. Synthetic B2 probe at the end arms the
# measured note 13 path with a fresh trigger file.
# Usage: test_helper_capture.sh <libwingman-helper.so>
set -u
HELPER=${1:?usage: test_helper_capture.sh <libwingman-helper.so>}
[ -f "$HELPER" ] || { echo "FAIL: helper not found: $HELPER"; exit 1; }
HELPER=$(CDPATH= cd -- "$(dirname -- "$HELPER")" && pwd)/$(basename -- "$HELPER")
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
failures=0
check() {
  if [ "$2" != "$3" ]; then
    echo "FAIL: $1 (expected '$2', got '$3')"; failures=$(( failures + 1 ))
  else
    echo "ok: $1"
  fi
}

# Fake surface: regular file pre-filled with a B2-like press.
python3 -c "
import sys
open(sys.argv[1],'wb').write(bytes([0x90,42,127]))
" "$TMP/surface"

run_probe() {  # $1 = capture 1/0, $2 = log path
  WINGMAN_HELPER_SURFACE_PATH="$TMP/surface" \
  WINGMAN_HELPER_CAPTURE="$1" \
  WINGMAN_HELPER_CAPTURE_LOG="$2" \
  WINGMAN_HELPER_ENABLE=0 WINGMAN_HELPER_SYNTH_B2=0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, sys
fd = os.open(sys.argv[1], os.O_RDWR)
data = os.read(fd, 3)                     # rx: panel to stock
os.write(fd, bytes([0x90,36,0]))          # tx: stock to panel
os.close(fd)
sys.stdout.write(data.hex())
" "$TMP/surface"
}

out=$(run_probe 1 "$TMP/capture.log")
check "rx bytes pass through unchanged" "902a7f" "$out"
log=$(cat "$TMP/capture.log" 2>/dev/null)
case "$log" in *"dir=open"*) r=yes ;; *) r=no ;; esac
check "capture logs surface open" yes "$r"
case "$log" in *"dir=tx"*"hex=90 24 00"*) r=yes ;; *) r=no ;; esac
check "capture logs tx bytes hex" yes "$r"
case "$log" in *"dir=rx"*"hex=90 2a 7f"*) r=yes ;; *) r=no ;; esac
check "capture logs rx bytes hex" yes "$r"
case "$log" in *"dir=close"*) r=yes ;; *) r=no ;; esac
check "capture logs surface close" yes "$r"
case "$log" in *"synthetic"*) r=yes ;; *) r=no ;; esac
check "no synthetic bytes with synthetic off" no "$r"

out=$(run_probe 0 "$TMP/capture-off.log")
check "capture off still passes bytes" "902a7f" "$out"
if [ -f "$TMP/capture-off.log" ]; then r=yes; else r=no; fi
check "capture off writes no log" no "$r"

# Auto resolution by name: card numbers flipped, External MIDI
# on card 0, Control Surface on card 1. Only midiC1D0 may log.
mkdir -p "$TMP/dev/snd"
python3 -c "
import sys
for name in ('midiC0D0','midiC1D0'):
    open(sys.argv[1]+'/'+name,'wb').write(bytes([0x90,42,127]))
" "$TMP/dev/snd"
cat > "$TMP/cards" <<'CARDS'
 0 [ExternalMIDI   ]: SerialMIDI - External MIDI at serial1
 1 [ControlSurfac ]: SerialMIDI - Control Surface at serial0
CARDS
run_auto_probe() {  # $1 = device path, $2 = log path
  WINGMAN_HELPER_SURFACE_PATH=auto \
  WINGMAN_HELPER_SURFACE_DEV_PREFIX="$TMP/dev/snd" \
  WINGMAN_HELPER_ASOUND_CARDS="$TMP/cards" \
  WINGMAN_HELPER_CAPTURE=1 \
  WINGMAN_HELPER_CAPTURE_LOG="$2" \
  WINGMAN_HELPER_ENABLE=0 WINGMAN_HELPER_SYNTH_B2=0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, sys
fd = os.open(sys.argv[1], os.O_RDWR)
data = os.read(fd, 3)
os.close(fd)
sys.stdout.write(data.hex())
" "$1"
}
out=$(run_auto_probe "$TMP/dev/snd/midiC1D0" "$TMP/auto-c1.log")
check "auto: Control Surface card 1 bytes pass" "902a7f" "$out"
case "$(cat "$TMP/auto-c1.log" 2>/dev/null)" in *"dir=rx"*"hex=90 2a 7f"*) r=yes ;; *) r=no ;; esac
check "auto: Control Surface card 1 is captured" yes "$r"
out=$(run_auto_probe "$TMP/dev/snd/midiC0D0" "$TMP/auto-c0.log")
check "auto: External MIDI card 0 bytes pass" "902a7f" "$out"
c0log=$(cat "$TMP/auto-c0.log" 2>/dev/null || true)
case "$c0log" in *"dir=open"*|*"dir=rx"*|*"dir=tx"*|*"dir=close"*) r=yes ;; *) r=no ;; esac
check "auto: External MIDI card 0 has no surface capture line" no "$r"
if [ -n "$c0log" ]; then
  echo "note: auto-c0.log created lazily (non-surface lines only):"
  echo "$c0log"
fi

# Synthetic B2 single pretend press: fresh trigger file, helper
# armed with measured note 13, poll wakes, press record first,
# release record after the measured hold.
printf 'b2 12345\n' > "$TMP/trigger"
out=$(WINGMAN_HELPER_SURFACE_PATH="$TMP/surface" \
  WINGMAN_HELPER_CAPTURE=1 WINGMAN_HELPER_CAPTURE_LOG="$TMP/synth.log" \
  WINGMAN_HELPER_ENABLE=1 WINGMAN_HELPER_SYNTH_B2=1 \
  WINGMAN_HELPER_B2_NOTE=13 WINGMAN_HELPER_B2_CHANNEL=0 \
  WINGMAN_HELPER_TRIGGER_PATH="$TMP/trigger" \
  WINGMAN_FIRMWARE=1.4.0.8 \
  WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, select, sys, time
fd = os.open(sys.argv[1], os.O_RDWR)
r,_,_ = select.select([fd], [], [], 2)
press = os.read(fd, 64)
time.sleep(0.2)
r,_,_ = select.select([fd], [], [], 2)
release = os.read(fd, 64)
sys.stdout.write(press.hex() + ' ' + release.hex())
" "$TMP/surface")
press_hex=$(echo "$out" | cut -d' ' -f1)
release_hex=$(echo "$out" | cut -d' ' -f2)
check "synthetic press record 32 bytes" "64" "${#press_hex}"
r=$(python3 -c "import sys; b=bytes.fromhex(sys.argv[1]); print('yes' if b[:2]==bytes([0,3]) and b[16:19]==bytes([0x90,13,127]) and not any(b[19:]) else 'no')" "$press_hex")
check "synthetic press shape 00 03 header, 90 0d 7f at offset 16" yes "$r"
check "synthetic release record 32 bytes" "64" "${#release_hex}"
r=$(python3 -c "import sys; b=bytes.fromhex(sys.argv[1]); print('yes' if b[:2]==bytes([0,3]) and b[16:19]==bytes([0x80,13,0]) and not any(b[19:]) else 'no')" "$release_hex")
check "synthetic release shape 80 0d 00 at offset 16" yes "$r"
case "$(cat "$TMP/synth.log" 2>/dev/null)" in *"dir=synthetic"*) r=yes ;; *) r=no ;; esac
check "synthetic bytes logged dir=synthetic" yes "$r"
# Stale trigger (10 s old) must not fire: read gets file bytes.
printf 'b2 99999\n' > "$TMP/trigger-stale"
python3 -c "import os,sys,time; t=time.time()-10; os.utime(sys.argv[1],(t,t))" "$TMP/trigger-stale"
out=$(WINGMAN_HELPER_SURFACE_PATH="$TMP/surface" \
  WINGMAN_HELPER_CAPTURE=0 \
  WINGMAN_HELPER_ENABLE=1 WINGMAN_HELPER_SYNTH_B2=1 \
  WINGMAN_HELPER_B2_NOTE=13 WINGMAN_HELPER_B2_CHANNEL=0 \
  WINGMAN_HELPER_TRIGGER_PATH="$TMP/trigger-stale" \
  WINGMAN_FIRMWARE=1.4.0.8 \
  WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, sys
fd = os.open(sys.argv[1], os.O_RDWR)
sys.stdout.write(os.read(fd, 3).hex())
" "$TMP/surface")
check "stale trigger ignored, physical bytes pass" "902a7f" "$out"

# General surface trigger: SEQ button via surface protocol.
printf 'surface 777 button seq\n' > "$TMP/trigger-surface"
out=$(WINGMAN_HELPER_SURFACE_PATH="$TMP/surface" \
  WINGMAN_HELPER_CAPTURE=0 \
  WINGMAN_HELPER_ENABLE=1 WINGMAN_HELPER_SYNTH_SURFACE=1 \
  WINGMAN_HELPER_TRIGGER_PATH="$TMP/trigger-surface" \
  WINGMAN_FIRMWARE=1.4.0.8 \
  WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, select, sys
fd = os.open(sys.argv[1], os.O_RDWR)
r,_,_ = select.select([fd], [], [], 2)
sys.stdout.write(os.read(fd, 64).hex())
" "$TMP/surface")
r=$(python3 -c "import sys; b=bytes.fromhex(sys.argv[1]); print('yes' if len(b)==32 and b[16:19]==bytes([0x90,7,127]) else 'no')" "$out")
check "surface trigger SEQ press note 7" yes "$r"

# 0.3.34 marker queue: rapid markers appended before one helper
# poll must all be logged in order, none overwritten.
python3 -c "import time; seq=int(time.time()*1000)*1000; open('$TMP/trigger-queue','w').write(''.join(f'surface {seq+i} capture_marker status_item{i}\n' for i in range(1,9)))"
WINGMAN_HELPER_SURFACE_PATH="$TMP/surface" \
  WINGMAN_HELPER_CAPTURE=1 WINGMAN_HELPER_CAPTURE_LOG="$TMP/queue.log" \
  WINGMAN_HELPER_ENABLE=1 WINGMAN_HELPER_SYNTH_SURFACE=1 \
  WINGMAN_HELPER_TRIGGER_PATH="$TMP/trigger-queue" \
  WINGMAN_FIRMWARE=1.4.0.8 \
  WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, select, sys
fd = os.open(sys.argv[1], os.O_RDWR)
select.select([fd], [], [], 1)
os.read(fd, 64)
os.close(fd)
" "$TMP/surface" >/dev/null
r=$(python3 -c "import sys; log=open(sys.argv[1]).read(); print('yes' if all(f'capture-marker status_item{i}' in log for i in range(1,9)) and [log.index(f'status_item{i}') for i in range(1,9)] == sorted(log.index(f'status_item{i}') for i in range(1,9)) else 'no')" "$TMP/queue.log")
check "rapid status markers queued in order" yes "$r"

# Ask-once (0.3.18): only the relaunched stock process (this
# preloaded probe) is told the exact card-root autorun.sh does
# not exist. Same-named files elsewhere stay visible, the file
# itself is untouched, and disarmed/wrong-fingerprint probes
# see it normally (second prompt returns, duplicate guard).
mkdir -p "$TMP/card/autorun/WingmanQOL"
printf 'card-entry\n' > "$TMP/card/autorun.sh"
printf 'mod-copy\n' > "$TMP/card/autorun/WingmanQOL/autorun.sh"
printf 'other\n' > "$TMP/card/other.txt"
run_askonce_probe() {  # $1 = ask-once 1/0, $2 = firmware
  WINGMAN_HELPER_SURFACE_PATH="$TMP/surface" \
  WINGMAN_HELPER_CAPTURE=1 WINGMAN_HELPER_CAPTURE_LOG="$TMP/askonce.log" \
  WINGMAN_HELPER_ENABLE=0 WINGMAN_HELPER_SYNTH_B2=0 \
  WINGMAN_HELPER_ASK_ONCE="$1" WINGMAN_HELPER_REBOOT_B2=0 \
  WINGMAN_CARD_ROOT="$TMP/card" \
  WINGMAN_FIRMWARE="$2" \
  WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
  LD_PRELOAD="$HELPER" python3 -c "
import errno, os, sys
card = sys.argv[1]
def probe(fn):
    try:
        fn()
        return 'visible'
    except OSError as e:
        return 'enoent' if e.errno == errno.ENOENT else 'errno%d' % e.errno
out = []
out.append(probe(lambda: os.stat(card + '/autorun.sh')))
out.append('access-no' if not os.access(card + '/autorun.sh', os.F_OK) else 'access-yes')
out.append(probe(lambda: os.open(card + '/autorun.sh', os.O_RDONLY)))
out.append(probe(lambda: open(card + '/autorun.sh')))
out.append(probe(lambda: os.stat(card + '/autorun/WingmanQOL/autorun.sh')))
out.append(probe(lambda: os.stat(card + '/other.txt')))
os.chdir(card)
out.append(probe(lambda: os.stat('autorun.sh')))
os.chdir(card + '/autorun/WingmanQOL')
out.append(probe(lambda: os.stat('autorun.sh')))
sys.stdout.write(' '.join(out))
" "$TMP/card"
}
out=$(run_askonce_probe 1 1.4.0.8)
check "ask-once hides only card-root autorun.sh (stat/access/open/fopen/relative)" \
  "enoent access-no enoent enoent visible visible enoent visible" "$out"
check "ask-once leaves autorun.sh file untouched" \
  "card-entry" "$(cat "$TMP/card/autorun.sh")"
case "$(cat "$TMP/askonce.log" 2>/dev/null)" in
  *"ask-once: hid card-root autorun.sh"*) r=yes ;; *) r=no ;;
esac
check "ask-once hide is logged" yes "$r"
out=$(run_askonce_probe 0 1.4.0.8)
check "ask-once off: autorun.sh visible again" \
  "visible access-yes visible visible visible visible visible visible" "$out"
out=$(run_askonce_probe 1 1.3.0.12)
check "ask-once wrong fingerprint: autorun.sh visible" \
  "visible access-yes visible visible visible visible visible visible" "$out"

# Reboot B2 (0.3.19 CC fix, 0.3.20 evidence): measured CC LED burst (tx) + B2 +
# B3 press (rx) arms conversion of the final poweroff call.
# Fake poweroff/reboot scripts record which one really ran.
mkdir -p "$TMP/fakebin"
for name in poweroff reboot; do
  cat > "$TMP/fakebin/$name" <<EOF
#!/bin/sh
printf '$name %s\n' "\$*" >> "\$WINGMAN_TEST_MARKER"
EOF
  chmod +x "$TMP/fakebin/$name"
done
run_reboot_probe() {  # $1 = rx notes csv, $2 = burst 1/0, $3 = mode system|exec, $4 = reboot_b2 1/0
  : > "$TMP/marker"
  WINGMAN_TEST_MARKER="$TMP/marker" \
  PATH="$TMP/fakebin:$PATH" \
  WINGMAN_HELPER_SURFACE_PATH="$TMP/surface-reboot" \
  WINGMAN_HELPER_CAPTURE=1 WINGMAN_HELPER_CAPTURE_LOG="$TMP/reboot.log" \
  WINGMAN_HELPER_ENABLE=0 WINGMAN_HELPER_SYNTH_B2=0 \
  WINGMAN_HELPER_ASK_ONCE=0 WINGMAN_HELPER_REBOOT_B2="$4" \
  WINGMAN_CARD_ROOT="$TMP/card" \
  WINGMAN_FIRMWARE=1.4.0.8 \
  WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
  LD_PRELOAD="$HELPER" python3 -c "
import os, sys
notes = [int(n) for n in sys.argv[1].split(',') if n]
burst = sys.argv[2] == '1'
mode = sys.argv[3]
def rec(status, note, vel):
    b = bytearray(32)
    b[1] = 3
    b[16], b[17], b[18] = status, note, vel
    return bytes(b)
rx = b''.join(rec(0x90, n, 127) + rec(0x80, n, 0) for n in notes)
open(sys.argv[4] + '.tmp', 'wb').write(rx)
os.rename(sys.argv[4] + '.tmp', sys.argv[4])  # setup write must not feed tx
fd = os.open(sys.argv[4], os.O_RDWR)
if burst:
    os.lseek(fd, len(rx), os.SEEK_SET)
    # Exact measured prompt burst bytes (2f hardware log):
    # b0 06 00 b0 07 00 b0 06 01 b0 07 01, heartbeat b0 35,
    # then 18 distinct controllers off (incl. heartbeat 0x35).
    tx = bytes([0xb0,0x06,0x00, 0xb0,0x07,0x00,
                0xb0,0x06,0x01, 0xb0,0x07,0x01,
                0xb0,0x35,0x01])
    for c in [0x37,0x36,0x09,0x52,0x51,0x50,0x49,0x23,0x0b,
              0x4a,0x28,0x06,0x07,0x01,0x00,0x35,0x24,0x2b]:
        tx += bytes([0xb0, c, 0x00])
    os.write(fd, tx)
os.lseek(fd, 0, os.SEEK_SET)
data = os.read(fd, len(rx))
assert data == rx, 'rx bytes altered'
os.close(fd)
if mode == 'exec':
    os.execv(sys.argv[5] + '/poweroff', ['poweroff'])
else:
    os.system('poweroff -w')
" "$1" "$2" "$3" "$TMP/surface-reboot" "$TMP/fakebin"
  cat "$TMP/marker"
}
: > "$TMP/reboot.log"
check "reboot-b2 disabled in code: burst+B2+B3 stays poweroff even env=1" \
  "poweroff -w" "$(run_reboot_probe 13,14 1 system 1)"
case "$(cat "$TMP/reboot.log" 2>/dev/null)" in
  *"reboot-b2 candidate-open"*|*"b2-recorded"*|*"armed("*|*"converting final"*) r=no ;;
  *) r=yes ;;
esac
check "reboot-b2 disabled: no candidate/record/arm/conversion logging" yes "$r"
# No-burst B2/B3 presses still log candidate state (evidence).
: > "$TMP/reboot.log"
run_reboot_probe 13,14 0 system 1 >/dev/null
case "$(cat "$TMP/reboot.log" 2>/dev/null)" in
  *"reboot-b2"*) r=no ;;
  *) r=yes ;;
esac
check "reboot-b2 disabled: B2/B3 presses produce no reboot logging" yes "$r"
check "reboot-b2 burst+B2+B1+B3 stays poweroff (B1 clears)" \
  "poweroff -w" "$(run_reboot_probe 13,12,14 1 system 1)"
check "reboot-b2 no burst: normal B2+B3 stays poweroff" \
  "poweroff -w" "$(run_reboot_probe 13,14 0 system 1)"
check "reboot-b2 burst+B3 only stays poweroff" \
  "poweroff -w" "$(run_reboot_probe 14 1 system 1)"
check "reboot-b2 disabled: exec poweroff stays poweroff" \
  "poweroff " "$(run_reboot_probe 13,14 1 exec 1)"
check "reboot-b2 off: burst+B2+B3 stays poweroff" \
  "poweroff -w" "$(run_reboot_probe 13,14 1 system 0)"

# Passive surface snapshot publication: TX LEDs, SysEx Pad RGB,
# RX knobs/fader/pad/SHIFT/unmeasured notes write WINGMAN_SURFACE_STATE_PATH.
cat > "$TMP/surf_rx" <<'EOF'
EOF
python3 -c "
import sys
rx = bytes([0xb0,16,77, 0xb0,20,99, 0xb0,19,45, 0x99,40,120, 0x90,49,127, 0x90,36,127])
open(sys.argv[1],'wb').write(rx)
" "$TMP/surface-state-bin"
WINGMAN_HELPER_SURFACE_PATH="$TMP/surface-state-bin" \
WINGMAN_SURFACE_STATE_PATH="$TMP/surface-state.txt" \
WINGMAN_HELPER_CAPTURE=0 \
WINGMAN_HELPER_ENABLE=1 WINGMAN_HELPER_REBOOT_B2=1 \
WINGMAN_FIRMWARE=1.4.0.8 \
WINGMAN_STOCK_BINARY_HASH=2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0 \
LD_PRELOAD="$HELPER" python3 -c "
import os, sys
fd = os.open(sys.argv[1], os.O_RDWR)
os.read(fd, 18)
os.lseek(fd, 18, os.SEEK_SET)
os.write(fd, bytes([0xb0,0x06,0x7f, 0xf0,0x47,0x7f,0x00,0x65,0x04,0x04,0x7f,0x10,0x00,0xf7]))
os.close(fd)
" "$TMP/surface-state-bin"
surf=$(cat "$TMP/surface-state.txt" 2>/dev/null)
case "$surf" in *"selectedPad=5"*"shiftHeld=1"*"knobs=77,-1,-1,45,99"*"cc19Seen=1"*"leds=6:127"*"pads=5:255:32:0"*) r=yes ;; *) r=no ;; esac
check "helper publishes surface state (LEDs, SysEx RGB, knobs, pad, SHIFT, CC19)" yes "$r"

if [ "$failures" -gt 0 ]; then
  echo "$failures helper capture test failures"
  exit 1
fi
echo "helper capture tests passed"
