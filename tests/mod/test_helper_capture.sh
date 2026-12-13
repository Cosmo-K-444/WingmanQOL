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
if [ -f "$TMP/auto-c0.log" ]; then r=yes; else r=no; fi
check "auto: External MIDI card 0 is not captured" no "$r"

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

if [ "$failures" -gt 0 ]; then
  echo "$failures helper capture test failures"
  exit 1
fi
echo "helper capture tests passed"
