#!/bin/sh
# One version source gate (0.3.30): kModVersion is the source.
# Every current-version label must match it, in source tree and,
# when a staging folder is given, in the packaged files too.
# Historical comments naming old versions are allowed; current
# labels (version=, splash, header, settings) are not.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
STAGE=${1:-}
VER=$(sed -n 's/.*kModVersion = "\([0-9.]*\)".*/\1/p' "$ROOT/mod/include/wingman/wingman.hpp" | head -1)
[ -n "$VER" ] || { echo "version gate: kModVersion not found" >&2; exit 1; }
fail=0
check() { # file pattern description
  if ! grep -q "$2" "$1" 2>/dev/null; then
    echo "version gate: $3 missing '$VER' in $1" >&2; fail=1
  fi
}
check "$ROOT/companion/src/store.ts" "COMPANION_VERSION = '$VER'" "companion header"
check "$ROOT/mod/scripts/supervisor.sh" "version=$VER" "supervisor start label"
check "$ROOT/mod/scripts/autorun.sh" "version=$VER" "autorun label"
check "$ROOT/mod/config/settings.conf.example" "settings ($VER)" "settings header"
if grep -h 'splash [0-9]' "$ROOT/mod/scripts/supervisor-lib.sh" | grep -qv "splash $VER"; then
  echo "version gate: stale splash label in supervisor-lib.sh" >&2; fail=1
fi
if grep -hE '(version=|splash )[0-9]' "$ROOT/mod/scripts/supervisor.sh" "$ROOT/mod/scripts/autorun.sh" "$ROOT/mod/scripts/supervisor-lib.sh" | grep -qvE "(version=|splash )$VER"; then
  echo "version gate: stale current-version label in scripts" >&2; fail=1
fi
if [ -n "$STAGE" ]; then
  check "$STAGE/autorun.sh" "version=$VER" "staged autorun label"
  check "$STAGE/WingmanQOL/scripts/supervisor.sh" "version=$VER" "staged supervisor label"
  check "$STAGE/WingmanQOL/settings.conf" "settings ($VER)" "staged settings header"
  if grep -rhE '(version=|splash )[0-9]' "$STAGE/autorun.sh" "$STAGE/WingmanQOL/scripts/" | grep -qvE "(version=|splash )$VER"; then
    echo "version gate: stale current-version label in staging" >&2; fail=1
  fi
  # Companion bundle and service binary must carry the version.
  grep -rq "$VER" "$STAGE/WingmanQOL/companion/" || { echo "version gate: companion bundle lacks $VER" >&2; fail=1; }
  grep -aq "$VER" "$STAGE/WingmanQOL/wingman-service" || { echo "version gate: service binary lacks $VER" >&2; fail=1; }
fi
[ "$fail" = 0 ] || exit 1
echo "version gate: all current labels $VER"
