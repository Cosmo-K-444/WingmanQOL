#!/bin/sh
# WingmanQOL card entry point (0.3.21). autorun.sh lives at the
# card root in both supported layouts:
#   root layout:    <card>/WingmanQOL/
#   autorun layout: <card>/autorun/WingmanQOL/  (Kramer's new card)
#
# Boot flow on firmware 1.4.0.8:
#   - Developer Mode on: the unit asks at each start whether to run
#     the card script. Answer Yes to the FIRST prompt. Ask-once
#     (0.3.21) should stop the relaunched stock asking a second
#     time; this file itself is never renamed, hidden or moved.
#     If a second prompt still appears, answer No: the duplicate
#     guard refuses a second supervisor/stock launch. "No" (or no
#     answer) to the first prompt stays fully stock.
#   - Card out: fully stock. Nothing is flashed, ever.
#   - Layout detection (0.3.16): a complete layout wins; a stray
#     root WingmanQOL containing only logs/tls (created by the
#     0.3.15 service launched with only the card root) must not
#     shadow a complete autorun/WingmanQOL. If both layouts are
#     complete, the root layout wins deterministically (see
#     docs/INSTALL.md). A stray folder is logged, never auto-moved
#     or auto-deleted.
set -u
CARD_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

wm_layout_complete() {
  [ -f "$1/companion/index.html" ] && [ -f "$1/settings.conf" ] && \
  [ -f "$1/mod-pins.conf" ] && [ -f "$1/wingman-service" ] && \
  [ -f "$1/scripts/supervisor.sh" ] && [ -f "$1/scripts/supervisor-lib.sh" ]
}
wm_layout_score() {
  _score=0
  for _marker in companion/index.html settings.conf mod-pins.conf \
      wingman-service scripts/supervisor.sh scripts/supervisor-lib.sh; do
    [ -f "$1/$_marker" ] && _score=$(( _score + 1 ))
  done
  echo "$_score"
}
ROOT_MOD="$CARD_ROOT/WingmanQOL"
AUTO_MOD="$CARD_ROOT/autorun/WingmanQOL"
MOD_DIR=""
if wm_layout_complete "$AUTO_MOD" && ! wm_layout_complete "$ROOT_MOD"; then
  MOD_DIR="$AUTO_MOD"
elif wm_layout_complete "$ROOT_MOD"; then
  MOD_DIR="$ROOT_MOD"
elif [ -d "$ROOT_MOD" ] && [ -d "$AUTO_MOD" ]; then
  if [ "$(wm_layout_score "$AUTO_MOD")" -gt "$(wm_layout_score "$ROOT_MOD")" ]; then
    MOD_DIR="$AUTO_MOD"
  else
    MOD_DIR="$ROOT_MOD"
  fi
elif [ -d "$AUTO_MOD" ]; then
  MOD_DIR="$AUTO_MOD"
elif [ -d "$ROOT_MOD" ]; then
  MOD_DIR="$ROOT_MOD"
fi
if [ -z "$MOD_DIR" ]; then
  exit 0  # nothing to run; stock continues
fi
export WINGMAN_CARD_ROOT="$CARD_ROOT"
export WINGMAN_MOD_DIR="$MOD_DIR"
mkdir -p "$MOD_DIR/logs"
printf '%s autorun: Developer Mode Yes path taken version=0.3.21 card_root=%s mod_dir=%s (ask-once should skip second prompt; if it appears answer No, duplicate guard refuses a second launch)\n' \
  "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" "$CARD_ROOT" "$MOD_DIR" \
  >> "$MOD_DIR/logs/supervisor.log"
if [ "$MOD_DIR" = "$AUTO_MOD" ] && [ -d "$ROOT_MOD" ] && \
   ! wm_layout_complete "$ROOT_MOD"; then
  printf '%s autorun: stray incomplete root WingmanQOL detected at %s; complete autorun layout chosen; stray left untouched (manual migration in docs/INSTALL.md)\n' \
    "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" "$ROOT_MOD" \
    >> "$MOD_DIR/logs/supervisor.log"
fi
# Reference-mod method: copy supervisor to /run, start as systemd unit.
RUN_DIR=${WINGMAN_RUN_DIR:-/run/wingman-qol}
mkdir -p "$RUN_DIR" 2>/dev/null || RUN_DIR="$MOD_DIR/scripts"
# Duplicate guard (0.3.15, kept in 0.3.16, hardware-proven): second
# autorun must exit, never fall through to a second
# supervisor/stock launch.
if [ -d "$RUN_DIR/supervisor.lock" ]; then
  printf '%s autorun: supervisor lock present; duplicate launch refused before staging (second prompt should be answered No)\n' "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" >> "$MOD_DIR/logs/supervisor.log"
  exit 0
fi
cp "$MOD_DIR/scripts/supervisor.sh" "$RUN_DIR/supervisor.sh" 2>/dev/null || true
cp "$MOD_DIR/scripts/supervisor-lib.sh" "$RUN_DIR/supervisor-lib.sh" 2>/dev/null || true
chmod +x "$RUN_DIR/supervisor.sh" 2>/dev/null || true
export WINGMAN_RUN_DIR="$RUN_DIR"
if [ "${WINGMAN_NO_SYSTEMD_RUN:-0}" != "1" ] && command -v systemd-run >/dev/null 2>&1; then
  if systemd-run --collect --unit=wingman-qol-supervisor -E "WINGMAN_CARD_ROOT=$CARD_ROOT" -E "WINGMAN_MOD_DIR=$MOD_DIR" -E "WINGMAN_RUN_DIR=$RUN_DIR" /bin/sh "$RUN_DIR/supervisor.sh" 2>/dev/null; then
    exit 0
  fi
  # systemd-run failure may mean unit already active (duplicate
  # autorun). Never fall through to exec in that case.
  if systemctl is-active --quiet wingman-qol-supervisor 2>/dev/null; then
    printf '%s autorun: supervisor unit already active; duplicate launch refused\n' "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" >> "$MOD_DIR/logs/supervisor.log"
    exit 0
  fi
  _lock_pid=$(cat "$RUN_DIR/supervisor.lock/pid" 2>/dev/null || echo "")
  if [ -n "$_lock_pid" ] && kill -0 "$_lock_pid" 2>/dev/null; then exit 0; fi
fi
WINGMAN_CARD_ROOT="$CARD_ROOT" WINGMAN_MOD_DIR="$MOD_DIR" \
  exec sh "$RUN_DIR/supervisor.sh"
