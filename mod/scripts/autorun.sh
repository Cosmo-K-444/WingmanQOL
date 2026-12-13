#!/bin/sh
# WingmanQOL card entry point. The packaging tool copies this to the
# card root as autorun.sh; everything else lives in WingmanQOL/.
#
# Boot flow on firmware 1.4.0.8:
#   - Developer Mode on: the unit asks at each start whether to run
#     the card script. "Yes" runs this file. "No" (or no answer)
#     stays fully stock and this file never runs.
#   - Card out: fully stock. Nothing is flashed, ever.
#   - First boot is read-only outside WingmanQOL/: this script only
#     writes logs inside WingmanQOL/ and hands over to the supervisor.
set -u
CARD_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
MOD_DIR="$CARD_ROOT/WingmanQOL"
if [ ! -d "$MOD_DIR" ]; then
  exit 0  # nothing to run; stock continues
fi
mkdir -p "$MOD_DIR/logs"
printf '%s autorun: Developer Mode Yes path taken\n' \
  "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" >> "$MOD_DIR/logs/supervisor.log"
# Reference-mod method: copy supervisor to /run, start as systemd unit.
RUN_DIR=${WINGMAN_RUN_DIR:-/run/wingman-qol}
mkdir -p "$RUN_DIR" 2>/dev/null || RUN_DIR="$MOD_DIR/scripts"
cp "$MOD_DIR/scripts/supervisor.sh" "$RUN_DIR/supervisor.sh" 2>/dev/null || true
cp "$MOD_DIR/scripts/supervisor-lib.sh" "$RUN_DIR/supervisor-lib.sh" 2>/dev/null || true
chmod +x "$RUN_DIR/supervisor.sh" 2>/dev/null || true
if [ "${WINGMAN_NO_SYSTEMD_RUN:-0}" != "1" ] && command -v systemd-run >/dev/null 2>&1; then
  if systemd-run --collect --unit=wingman-qol-supervisor       -E "WINGMAN_CARD_ROOT=$CARD_ROOT" /bin/sh "$RUN_DIR/supervisor.sh" 2>/dev/null; then
    exit 0
  fi
fi
WINGMAN_CARD_ROOT="$CARD_ROOT" exec sh "$RUN_DIR/supervisor.sh"
