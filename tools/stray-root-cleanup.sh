#!/bin/sh
# WingmanQOL stray root folder cleanup (0.3.17, install-time only).
#
# The 0.3.15 service created a stray root WingmanQOL/ containing
# only logs/ and tls/ beside the real autorun/WingmanQOL/. This
# tool is dry-run by default and never runs at boot. With --apply
# it refuses unless ALL of these hold:
#   a. autorun/WingmanQOL is a complete layout (companion,
#      settings, pins, service, supervisor scripts).
#   b. Stray root WingmanQOL contains only logs/ and/or tls/.
#   c. Nothing else is in the stray folder.
# On apply, stray logs/ and tls/ are moved WHOLE into
# autorun/WingmanQOL/backups/stray-root-<timestamp>/ so a
# certificate/key pair is never split or mixed with the real
# pair, then the empty stray folder is removed. User data is
# never deleted: everything stray is preserved in the backup.
# Usage: stray-root-cleanup.sh <card-root> [--apply]
set -eu
CARD=${1:?usage: stray-root-cleanup.sh <card-root> [--apply]}
MODE=${2:-dry-run}
REAL="$CARD/autorun/WingmanQOL"
STRAY="$CARD/WingmanQOL"

complete() {
  [ -f "$1/companion/index.html" ] && [ -f "$1/settings.conf" ] &&
  [ -f "$1/mod-pins.conf" ] && [ -f "$1/wingman-service" ] &&
  [ -f "$1/scripts/supervisor.sh" ] &&
  [ -f "$1/scripts/supervisor-lib.sh" ]
}
if ! complete "$REAL"; then
  echo "refusing: $REAL is not a complete layout" >&2; exit 1
fi
if [ ! -d "$STRAY" ]; then
  echo "no stray root WingmanQOL at $STRAY; nothing to do"; exit 0
fi
for entry in "$STRAY"/* "$STRAY"/.[!.]*; do
  [ -e "$entry" ] || continue
  case "$(basename "$entry")" in
    logs|tls) ;;
    *) echo "refusing: stray contains unexpected entry $entry; keep it until identified" >&2; exit 1 ;;
  esac
done
echo "stray root WingmanQOL: $STRAY (only logs/ and/or tls/)"
echo "real layout: $REAL (complete)"
if [ "$MODE" != "--apply" ]; then
  echo "dry-run only; re-run with --apply after companion HTTP+HTTPS verification"
  exit 0
fi
TS=$(date '+%Y%m%d-%H%M%S')
DEST="$REAL/backups/stray-root-$TS"
mkdir -p "$DEST"
for name in logs tls; do
  if [ -e "$STRAY/$name" ]; then
    mv "$STRAY/$name" "$DEST/$name"
    echo "preserved stray $name whole at $DEST/$name (cert/key pair never split or mixed)"
  fi
done
rmdir "$STRAY"
echo "stray root WingmanQOL removed; preserved copy at $DEST"
echo "verify: boot Yes first (No second if prompted), companion HTTP+HTTPS load, log mod_dir=$REAL"
