#!/bin/sh
# Stray root cleanup tool tests: dry-run default, refusal cases,
# whole logs/tls preservation, no deletion of user data.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok - $1"; else echo "FAIL - $1: want [$2] got [$3]"; fail=1; fi; }

CARD="$TMP/card"
mkdir -p "$CARD/autorun/WingmanQOL/companion" "$CARD/autorun/WingmanQOL/scripts" \
  "$CARD/WingmanQOL/logs" "$CARD/WingmanQOL/tls"
: > "$CARD/autorun/WingmanQOL/companion/index.html"
: > "$CARD/autorun/WingmanQOL/settings.conf"
: > "$CARD/autorun/WingmanQOL/mod-pins.conf"
: > "$CARD/autorun/WingmanQOL/wingman-service"
: > "$CARD/autorun/WingmanQOL/scripts/supervisor.sh"
: > "$CARD/autorun/WingmanQOL/scripts/supervisor-lib.sh"
echo stray-log > "$CARD/WingmanQOL/logs/supervisor.log"
echo stray-cert > "$CARD/WingmanQOL/tls/cert.pem"
echo stray-key > "$CARD/WingmanQOL/tls/key.pem"

sh "$ROOT/tools/stray-root-cleanup.sh" "$CARD" >/dev/null
[ -d "$CARD/WingmanQOL" ] && r=yes || r=no
check "dry-run removes nothing" yes "$r"

echo surprise > "$CARD/WingmanQOL/settings.conf"
if sh "$ROOT/tools/stray-root-cleanup.sh" "$CARD" --apply >/dev/null 2>&1; then r=ok; else r=refused; fi
check "unexpected stray entry refused" refused "$r"
rm "$CARD/WingmanQOL/settings.conf"

sh "$ROOT/tools/stray-root-cleanup.sh" "$CARD" --apply >/dev/null
[ -d "$CARD/WingmanQOL" ] && r=yes || r=no
check "apply removes stray folder" no "$r"
found=$(find "$CARD/autorun/WingmanQOL/backups" -name supervisor.log | head -1)
check "stray log preserved whole" stray-log "$(cat "$found")"
cert=$(find "$CARD/autorun/WingmanQOL/backups" -name cert.pem | head -1)
key=$(find "$CARD/autorun/WingmanQOL/backups" -name key.pem | head -1)
check "cert preserved" stray-cert "$(cat "$cert")"
check "key preserved beside cert" "$(dirname "$cert")" "$(dirname "$key")"

# Incomplete real layout refused.
CARD2="$TMP/card2"; mkdir -p "$CARD2/WingmanQOL/logs"
if sh "$ROOT/tools/stray-root-cleanup.sh" "$CARD2" --apply >/dev/null 2>&1; then r=ok; else r=refused; fi
check "incomplete real layout refused" refused "$r"

[ "$fail" = 0 ] && echo "stray cleanup tests passed" || exit 1
