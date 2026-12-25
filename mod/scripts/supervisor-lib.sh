# WingmanQOL supervisor logic, kept in a library so tests can source it
# without launching anything. POSIX sh. No side effects on source.

# wm_is_short_run <duration-seconds> <threshold-seconds>
wm_is_short_run() {
  [ "$1" -lt "$2" ]
}

# wm_next_short_count <previous-count> <duration> <threshold>
# Echoes the new consecutive short-run count.
wm_next_short_count() {
  if wm_is_short_run "$2" "$3"; then
    echo $(( $1 + 1 ))
  else
    echo 0
  fi
}

# wm_should_fallback <short-count> <max-short-runs>
wm_should_fallback() {
  [ "$1" -ge "$2" ]
}

# wm_classify_firmware <stock-binary-hash> <pins-file>
# Pins file lines: <firmware> <sha256>. Echoes firmware or "unknown".
wm_classify_firmware() {
  _hash=$1
  _pins=$2
  [ -n "$_hash" ] || { echo unknown; return; }
  [ -f "$_pins" ] || { echo unknown; return; }
  while read -r _fw _pin _rest; do
    case "$_fw" in ''|'#'*) continue ;; esac
    if [ "$_pin" = "$_hash" ]; then
      echo "$_fw"
      return
    fi
  done < "$_pins"
  echo unknown
}

# wm_first4096_bytes <path>
# Byte count dd can read from the first block. dd, not head: on the
# unit (capture v1, 12 Dec 2026) head produced no bytes for the stock
# binary at "/usr/bin/MPC Sample", so the hash came out as the
# empty-input hash. Paths are quoted throughout; the space in the
# stock binary name must survive every probe.
wm_first4096_bytes() {
  [ -f "$1" ] || { echo 0; return; }
  dd if="$1" bs=4096 count=1 2>/dev/null | wc -c | tr -d ' '
}

# wm_first4096_hash <path>
# sha256 of the first 4096 bytes via dd. Fails (no output) when no
# bytes can be read, so an unreadable binary never pins as the
# empty-input hash.
wm_first4096_hash() {
  [ -f "$1" ] || return 1
  [ "$(wm_first4096_bytes "$1")" -gt 0 ] 2>/dev/null || return 1
  dd if="$1" bs=4096 count=1 2>/dev/null | sha256sum | awk '{print $1}'
}

# wm_stock_binary_hash <stock-app-path>
# Hash of the first 4096 bytes: stable identity, cheap to capture.
wm_stock_binary_hash() {
  wm_first4096_hash "$1"
}

# wm_stock_process_seen [root-prefix]
# True when a stock app process is visible: /proc/<pid>/comm naming
# it, or a ps line naming it that is not our own script, the boot
# launcher, or the probe itself. Our script path also contains
# "MPC Sample" (the card mount), hence the exclusions.
wm_stock_process_seen() {
  _root=${1:-${WINGMAN_CAPTURE_ROOT:-}}
  for _comm in "$_root"/proc/[0-9]*/comm; do
    [ -f "$_comm" ] || continue
    IFS= read -r _name < "$_comm" 2>/dev/null || continue
    case "$_name" in
      *"MPC Sample"*) return 0 ;;
    esac
  done
  _ps=$(ps aux 2>/dev/null || ps 2>/dev/null) || return 1
  printf '%s\n' "$_ps" | grep -F 'MPC Sample' \
    | grep -v -i -E 'sampleboot|wingman|autorun|grep' \
    | grep -q . 2>/dev/null
}

# wm_verify_mod_pins <mod-dir> <pins-file>
# Pins file lines: <sha256>  <path-relative-to-mod-dir>.
# Returns non-zero on any mismatch or missing file.
wm_verify_mod_pins() {
  _dir=$1
  _pins=$2
  [ -f "$_pins" ] || return 1
  while IFS= read -r _line || [ -n "$_line" ]; do
    _line=$(printf '%s' "$_line" | tr -d '\r')
    case "$_line" in ''|'#'*) continue ;; esac
    _pin=${_line%%  *}
    _rel=${_line#*  }
    if [ "$_pin" = "$_line" ] || [ -z "$_rel" ]; then
      # Fallback to single-space separation if needed
      _pin=${_line%% *}
      _rel=${_line#* }
    fi
    case "$_pin" in ''|'#'*) continue ;; esac
    case "$_rel" in '*'*) _rel=${_rel#\*} ;; esac
    [ -f "$_dir/$_rel" ] || return 1
    _actual=$(sha256sum "$_dir/$_rel" | awk '{print $1}')
    [ "$_actual" = "$_pin" ] || return 1
  done < "$_pins"
  return 0
}

# --- 0.3.16 card layout detection ---
# Two layouts are supported, both with autorun.sh at the card root:
#   root layout:    <card>/WingmanQOL/
#   autorun layout: <card>/autorun/WingmanQOL/  (Kramer's new card)
# Hardware evidence (0.3.15): the service was launched with only the
# card root, looked for <root>/WingmanQOL/companion, companion 404'd
# on HTTP+HTTPS, and it created a stray root WingmanQOL/logs+tls.
# That stray folder must never shadow the complete autorun layout.
# Rule: a complete layout wins. If both are complete the choice is
# deterministic: the root layout wins (documented in docs/INSTALL.md;
# remove/rename one copy to change it). If neither is complete, the
# layout with more completeness markers wins, ties go to root.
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
# wm_resolve_mod_dir <card-root>: echoes the chosen mod dir, or
# nothing when neither layout exists.
wm_resolve_mod_dir() {
  _root_mod="$1/WingmanQOL"
  _auto_mod="$1/autorun/WingmanQOL"
  if wm_layout_complete "$_auto_mod" && ! wm_layout_complete "$_root_mod"; then
    echo "$_auto_mod"; return 0
  fi
  if wm_layout_complete "$_root_mod"; then
    echo "$_root_mod"; return 0
  fi
  if [ -d "$_root_mod" ] && [ -d "$_auto_mod" ]; then
    if [ "$(wm_layout_score "$_auto_mod")" -gt "$(wm_layout_score "$_root_mod")" ]; then
      echo "$_auto_mod"
    else
      echo "$_root_mod"
    fi
    return 0
  fi
  [ -d "$_auto_mod" ] && { echo "$_auto_mod"; return 0; }
  [ -d "$_root_mod" ] && { echo "$_root_mod"; return 0; }
  return 1
}
# wm_stray_root_mod <card-root> <chosen-mod-dir>: true when a stray
# incomplete root WingmanQOL sits beside a chosen autorun layout.
# Callers log it; nothing auto-deletes or auto-moves user files.
wm_stray_root_mod() {
  [ "$2" = "$1/autorun/WingmanQOL" ] && [ -d "$1/WingmanQOL" ] && \
    ! wm_layout_complete "$1/WingmanQOL"
}

# wm_write_allowed <card-root> <absolute-path> [mod-dir]
# Writes are allowed only inside the actual mod directory or to a
# .wmqol sidecar under the card root. Traversal is refused. With an
# explicit mod dir (0.3.16) a stray root WingmanQOL is NOT writable
# when the mod lives in autorun/WingmanQOL; without one the legacy
# root layout is assumed.
wm_write_allowed() {
  _root=$1
  _path=$2
  _mod=${3:-$_root/WingmanQOL}
  case "$_mod" in */) _mod=${_mod%/} ;; esac
  case "$_path" in
    *".."*) return 1 ;;
    "$_mod"/*) return 0 ;;
    "$_root"/*.wmqol) return 0 ;;
    *) return 1 ;;
  esac
}

# wm_log <mod-dir> <message...>  (append under WingmanQOL/logs only)
wm_log() {
  _dir=$1; shift
  mkdir -p "$_dir/logs" 2>/dev/null
  printf '%s %s\n' "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" "$*" >> "$_dir/logs/supervisor.log"
  command -v sync >/dev/null 2>&1 && sync "$_dir/logs/supervisor.log" 2>/dev/null || sync 2>/dev/null || true
}


# --- 0.3.15 duplicate-supervisor / shutdown guard ---
# Hardware fault: a second autorun started from inside the
# original stock process; systemd-run failed because the unit
# name was taken and autorun fell through to exec a second
# supervisor, which launched duplicate stock in a crash loop.
# Atomic mkdir lock in /run (cleared each boot) held for the
# supervisor lifetime; a second launch exits without touching
# stock, splash, gadget, or companion.
wm_supervisor_lock_dir() { echo "${WINGMAN_SUPERVISOR_LOCK:-${WINGMAN_RUN_DIR:-/run/wingman-qol}/supervisor.lock}"; }
wm_pid_alive() { [ -n "${1:-}" ] && kill -0 "$1" 2>/dev/null; }
wm_pid_is_supervisor() {
  wm_pid_alive "$1" || return 1
  if [ -r "/proc/$1/cmdline" ]; then
    tr '\0' ' ' < "/proc/$1/cmdline" 2>/dev/null | grep -q 'supervisor\.sh' || return 1
  fi
  return 0
}
wm_acquire_supervisor_lock() {
  _lock=$(wm_supervisor_lock_dir); mkdir -p "$(dirname "$_lock")" 2>/dev/null || return 1
  if mkdir "$_lock" 2>/dev/null; then echo $$ > "$_lock/pid"; WM_SUPERVISOR_LOCK_HELD=1; return 0; fi
  # Contender may arrive between mkdir and pid write: wait briefly, never steal.
  _tries=0; _pid=""
  while [ "$_tries" -lt 20 ]; do
    _pid=$(cat "$_lock/pid" 2>/dev/null || echo "")
    [ -n "$_pid" ] && break
    sleep 0.1 2>/dev/null || sleep 1; _tries=$(( _tries + 1 ))
  done
  if [ "$_pid" = "$$" ]; then WM_SUPERVISOR_LOCK_HELD=1; return 0; fi
  if wm_pid_is_supervisor "$_pid"; then return 2; fi
  [ -z "$_pid" ] && return 2
  # Stale/reused pid: atomic rename reclaim, only one reclaimer wins.
  _stale="$_lock.stale.$$"
  mv "$_lock" "$_stale" 2>/dev/null || return 2
  rm -rf "$_stale" 2>/dev/null
  if mkdir "$_lock" 2>/dev/null; then echo $$ > "$_lock/pid"; WM_SUPERVISOR_LOCK_HELD=1; return 0; fi
  return 2
}
wm_release_supervisor_lock() {
  [ "${WM_SUPERVISOR_LOCK_HELD:-0}" = "1" ] || return 0
  _lock=$(wm_supervisor_lock_dir); _pid=$(cat "$_lock/pid" 2>/dev/null || echo "")
  [ "$_pid" = "$$" ] && rm -rf "$_lock" 2>/dev/null
  WM_SUPERVISOR_LOCK_HELD=0
}
wm_supervisor_already_running() {
  _lock=$(wm_supervisor_lock_dir); _pid=$(cat "$_lock/pid" 2>/dev/null || echo "")
  [ -n "$_pid" ] && [ "$_pid" != "$$" ] && wm_pid_is_supervisor "$_pid"
}
# True when shutdown/reboot is in progress or supervisor got
# TERM/INT: stock exit then must NOT relaunch or splash.
wm_system_shutting_down() {
  [ "${WM_SHUTDOWN_REQUESTED:-0}" = "1" ] && return 0
  [ "${WINGMAN_SHUTTING_DOWN:-0}" = "1" ] && return 0
  [ -e "${WINGMAN_SHUTDOWN_SCHEDULED:-/run/systemd/shutdown/scheduled}" ] && return 0
  if command -v systemctl >/dev/null 2>&1; then
    _state=$(systemctl is-system-running 2>/dev/null || echo "")
    [ "$_state" = "stopping" ] && return 0
  fi
  return 1
}

# wm_capture_identity <mod-dir> [root-prefix]
# Read-only build-identity capture v2, run on every Yes boot before
# any mod activation, so Step 4 needs no network/developer shell.
# Writes ONLY <mod-dir>/logs/capture.txt. Reads only: date, uname,
# os-release, stock-process wait, process list, stock app candidates
# in /usr/bin (mpc/sample/akai in the name) with ls -l, size/mtime,
# first-4096 byte count + sha256 via dd (head read nothing on the
# unit in capture v1) and build-id if readelf is available, service
# listing + ac50.service / az0x-usb-gadget@.service unit files, USB
# gadget config + function attribute values (ncm dev/host addr and
# ifname, uac2 channel masks and sample rates, midi port counts),
# ip addr, /proc/asound/cards, mounts.
# Capture can run before the stock app starts (boot launcher route:
# splash only, stock service not yet active), so it waits/retry up
# to WINGMAN_CAPTURE_WAIT_SECONDS (default 60, poll
# WINGMAN_CAPTURE_POLL_SECONDS default 2) for the stock process and
# records whether it was seen. The wait is capped: boot is delayed
# by at most the limit, never blocked indefinitely. Set the wait to
# 0 (supervisor.conf CAPTURE_WAIT_SECONDS) to skip it.
# Root prefix defaults to $WINGMAN_CAPTURE_ROOT (empty on the unit);
# tests point it at a fake root. Every probe is guarded: a missing
# tool or file records "(unavailable)" and capture continues.
# Returns non-zero only if capture.txt itself cannot be written;
# the caller must continue to stock either way.
wm_capture_identity() {
  _mod=$1
  _root=${2:-${WINGMAN_CAPTURE_ROOT:-}}
  _wait=${WINGMAN_CAPTURE_WAIT_SECONDS:-0}
  _poll=${WINGMAN_CAPTURE_POLL_SECONDS:-2}
  case "$_wait" in ''|*[!0-9]*) _wait=60 ;; esac
  case "$_poll" in ''|*[!0-9]*|0) _poll=2 ;; esac
  mkdir -p "$_mod/logs" 2>/dev/null || return 1
  {
    echo "=== WingmanQOL capture v2 ==="
    echo "--- date"
    date '+%Y-%m-%dT%H:%M:%S%z' 2>/dev/null || echo "(unavailable)"
    echo "--- uname"
    uname -a 2>/dev/null || echo "(unavailable)"
    echo "--- os-release"
    cat "$_root/etc/os-release" 2>/dev/null || echo "(unavailable)"
    echo "--- stock app process wait"
    _elapsed=0
    _seen=no
    while :; do
      if wm_stock_process_seen "$_root"; then
        _seen=yes
        break
      fi
      [ "$_elapsed" -ge "$_wait" ] && break
      sleep "$_poll" 2>/dev/null || break
      _elapsed=$(( _elapsed + _poll ))
    done
    echo "stock-process-seen $_seen waited=${_elapsed}s limit=${_wait}s"
    echo "--- processes"
    ps aux 2>/dev/null || ps 2>/dev/null || echo "(unavailable)"
    echo "--- stock app candidates in /usr/bin (mpc/sample/akai)"
    _found=0
    for _f in "$_root/usr/bin"/*; do
      [ -f "$_f" ] || continue
      _name=$(basename "$_f" | tr 'A-Z' 'a-z')
      case "$_name" in
        *mpc*|*sample*|*akai*) ;;
        *) continue ;;
      esac
      _found=1
      ls -l "$_f" 2>/dev/null || echo "$_f"
      # Size + mtime from ls -l fields (no full-file read, no stat
      # dependency): size is field 5, date fields 6-8.
      ls -l "$_f" 2>/dev/null | awk \
        -v p="$_f" '{printf "size-mtime %s size=%s mtime=%s %s %s\n", p, $5, $6, $7, $8}'
      _n=$(wm_first4096_bytes "$_f")
      echo "first4096-bytes $_f $_n"
      printf 'first4096-sha256 %s ' "$_f"
      wm_first4096_hash "$_f" 2>/dev/null || echo "(unavailable: no bytes read)"
      if [ "$_n" = "0" ]; then
        _diag=$(dd if="$_f" bs=4096 count=1 2>&1 >/dev/null)
        [ -n "$_diag" ] && echo "first4096-dd-error $_f $_diag"
        _diag=$(head -c 4096 "$_f" 2>&1 >/dev/null)
        [ -n "$_diag" ] && echo "first4096-head-error $_f $_diag"
        echo "first4096-diagnostic $_f dd and head both read 0 bytes"
      fi
      if command -v readelf >/dev/null 2>&1; then
        printf 'build-id %s ' "$_f"
        readelf -n "$_f" 2>/dev/null | grep -i 'build id' \
          || echo "(none exposed)"
      else
        echo "build-id $_f (readelf unavailable)"
      fi
    done
    [ "$_found" = "1" ] || echo "(no candidates found)"
    echo "--- services"
    if command -v systemctl >/dev/null 2>&1; then
      systemctl list-units --type=service --no-pager 2>/dev/null \
        || echo "(systemctl listing unavailable)"
      echo "--- stock service status"
      systemctl status ac50.service sampleboot.service \
        'az0x-usb-gadget@ac50.service' --no-pager 2>/dev/null \
        || echo "(systemctl status unavailable)"
    else
      echo "(systemctl unavailable)"
    fi
    ls "$_root/etc/systemd/system" 2>/dev/null || true
    ls "$_root/lib/systemd/system" 2>/dev/null || true
    ls "$_root/usr/lib/systemd/system" 2>/dev/null || true
    for _unit in ac50.service 'az0x-usb-gadget@.service'; do
      echo "--- unit file $_unit"
      _unit_found=0
      for _dir in etc/systemd/system lib/systemd/system \
          usr/lib/systemd/system; do
        if [ -f "$_root/$_dir/$_unit" ]; then
          _unit_found=1
          echo "path $_root/$_dir/$_unit"
          cat "$_root/$_dir/$_unit" 2>/dev/null \
            || echo "(unreadable)"
        fi
      done
      [ "$_unit_found" = "1" ] || echo "(unavailable)"
    done
    echo "--- usb gadget config"
    ls -R "$_root/sys/kernel/config/usb_gadget" 2>/dev/null \
      || echo "(unavailable)"
    echo "--- usb gadget function attributes"
    _attr_found=0
    for _g in "$_root/sys/kernel/config/usb_gadget"/*; do
      [ -d "$_g" ] || continue
      for _a in UDC idVendor idProduct bcdDevice; do
        [ -f "$_g/$_a" ] || continue
        _attr_found=1
        _v=$(cat "$_g/$_a" 2>/dev/null) \
          && echo "gadget-attr $_g/$_a = $_v" \
          || echo "gadget-attr $_g/$_a = (unavailable)"
      done
      for _fn in "$_g/functions"/*; do
        [ -d "$_fn" ] || continue
        _base=$(basename "$_fn")
        case "$_base" in
          ncm.*) _attrs="dev_addr host_addr ifname" ;;
          uac2.*) _attrs="c_chmask p_chmask c_srate p_srate c_ssize p_ssize" ;;
          midi.*) _attrs="in_ports out_ports" ;;
          *) continue ;;
        esac
        for _a in $_attrs; do
          _attr_found=1
          _v=$(cat "$_fn/$_a" 2>/dev/null) \
            && echo "gadget-attr $_fn/$_a = $_v" \
            || echo "gadget-attr $_fn/$_a = (unavailable)"
        done
      done
    done
    [ "$_attr_found" = "1" ] || echo "(unavailable)"
    echo "--- usb gadget scheme candidates"
    for _d in usr/share/az0x-usb-gadget usr/lib/az0x-usb-gadget \
        etc/az0x-usb-gadget usr/share/usb-gadget etc/usb-gadget \
        usr/share/az0x etc/az0x; do
      if [ -d "$_root/$_d" ]; then
        echo "scheme-dir /$_d"
        ls -R "$_root/$_d" 2>/dev/null || echo "(unreadable)"
      fi
    done
    echo "--- usb device controllers"
    ls "$_root/sys/class/udc" 2>/dev/null || echo "(unavailable)"
    echo "--- network"
    ip addr 2>/dev/null || ifconfig 2>/dev/null || echo "(unavailable)"
    echo "--- audio cards"
    cat "$_root/proc/asound/cards" 2>/dev/null || echo "(unavailable)"
    ls "$_root/proc/asound" 2>/dev/null || true
    echo "--- mounts"
    cat "$_root/proc/mounts" 2>/dev/null || mount 2>/dev/null \
      || echo "(unavailable)"
    echo "--- capture done"
  } > "$_mod/logs/capture.txt" 2>/dev/null || return 1
  return 0
}

# wm_setting_value <settings-file> <key-regex>
# Echoes the value, or nothing when the key/file is absent.
# Last occurrence wins: installs preserve settings.conf and arming
# edits may append corrected lines below earlier false/empty ones
# (13 Dec 2026: first-wins read stale helper.enabled=false while
# the file visibly ended true/true/13, so synthetic B2 never
# armed). CRLF from PC-side edits and spaces around '=' are
# tolerated for the same reason: "true\r" must read as true.
wm_setting_value() {
  [ -f "$1" ] || return 0
  sed -n "s/^$2[[:space:]]*=[[:space:]]*//p" "$1" 2>/dev/null \
    | tail -1 | tr -d '\r' \
    | sed 's/[[:space:]]*$//'
}

# wm_helper_should_preload <mod-dir> <firmware> <pins-ok:yes|no>
# Echoes yes/no. Capture increment (0.7.0): preload defaults ON
# when the capture keys are absent, because installs preserve the
# existing settings.conf (which predates the keys). Off switch,
# any one of: helper.preload=false, helper.capture=false, or a
# helper.off file in the mod folder. Wrong firmware, failed pins
# or a missing helper library also mean no (plain stock fallback).
wm_helper_should_preload() {
  _mod=$1; _fw=$2; _pins=$3
  [ "$_fw" = "1.4.0.8" ] || { echo no; return; }
  [ "$_pins" = "yes" ] || { echo no; return; }
  [ -f "$_mod/libwingman-helper.so" ] || { echo no; return; }
  [ -f "$_mod/helper.off" ] && { echo no; return; }
  [ "$(wm_setting_value "$_mod/settings.conf" 'helper\.preload')" = "false" ] \
    && { echo no; return; }
  [ "$(wm_setting_value "$_mod/settings.conf" 'helper\.capture')" = "false" ] \
    && { echo no; return; }
  echo yes
}

# wm_prepare_helper_preload <mod-dir>
# Copies the helper to /tmp (card is exFAT noexec, preload from
# the card may not map executable) and echoes the /tmp path.
# WINGMAN_HELPER_TMP_PATH overrides the destination (tests).
wm_prepare_helper_preload() {
  _dest=${WINGMAN_HELPER_TMP_PATH:-/tmp/libwingman-helper.so}
  cp "${2:-$1/libwingman-helper.so}" "$_dest" 2>/dev/null || return 1
  chmod +x "$_dest" 2>/dev/null || return 1
  echo "$_dest"
}

# wm_rotate_capture_log <mod-dir>
# Keeps one previous surface capture; the new boot starts clean
# so a measurement session reads only its own presses.
wm_rotate_capture_log() {
  _log="$1/logs/surface-capture.log"
  mkdir -p "$1/logs" 2>/dev/null
  [ -f "$_log" ] && mv -f "$_log" "$_log.prev" 2>/dev/null
  return 0
}

# wm_resolve_surface_path [root-prefix]
# Finds the panel control surface by NAME in /proc/asound/cards
# ("Control Surface at serial0") and echoes its raw MIDI device,
# e.g. /dev/snd/midiC1D0. Card numbers flip between boots (seen
# 13 Dec 2026: surface card 0 one boot, card 1 the next, with
# External MIDI taking card 0), so the number must never be
# assumed. Fails with no output when the name is not listed;
# the caller then passes "auto" and the helper resolves by name
# again at open time.
wm_resolve_surface_path() {
  _root=${1:-${WINGMAN_CAPTURE_ROOT:-}}
  _cards="$_root/proc/asound/cards"
  [ -f "$_cards" ] || return 1
  _path=$(awk '/Control Surface/ && $1 ~ /^[0-9]+$/ {
             print "/dev/snd/midiC" $1 "D0"; exit }' "$_cards" 2>/dev/null)
  [ -n "$_path" ] || return 1
  echo "$_path"
}

# wm_stage_supervisor <mod-dir> [run-dir]
# Reference-mod method: supervisor copied to /run so no card file stays
# open, then started from there. Echoes staged supervisor path.
wm_stage_supervisor() {
  _run=${2:-${WINGMAN_RUN_DIR:-/run/wingman-qol}}
  mkdir -p "$_run" 2>/dev/null || return 1
  cp "$1/scripts/supervisor.sh" "$_run/supervisor.sh" 2>/dev/null || return 1
  cp "$1/scripts/supervisor-lib.sh" "$_run/supervisor-lib.sh" 2>/dev/null || return 1
  chmod +x "$_run/supervisor.sh" 2>/dev/null || true
  echo "$_run/supervisor.sh"
}

# wm_select_helper_library <mod-dir> <firmware>
# Reference-mod method: firmware hash selects matching library.
# Deviation flagged: Wingman ships 1.4.0.8 only today.
wm_select_helper_library() {
  case "$2" in
    1.4.0.8)
      if [ -f "$1/libwingman-helper-1408.so" ]; then
        echo "$1/libwingman-helper-1408.so"
      elif [ -f "$1/libwingman-helper.so" ]; then
        echo "$1/libwingman-helper.so"
      else return 1; fi ;;
    *) return 1 ;;
  esac
}

# wm_stop_stock_wait <mod-dir> <service> <wait-seconds>
wm_stop_stock_wait() {
  _dir=$1; _svc=$2; _wait=${3:-30}
  if command -v systemctl >/dev/null 2>&1; then
    systemctl stop "$_svc" 2>/dev/null || wm_log "$_dir" "stock stop via systemctl failed or already stopped"
  fi
  _elapsed=0
  while [ "$_elapsed" -lt "$_wait" ]; do
    wm_stock_process_seen || return 0
    sleep 1; _elapsed=$(( _elapsed + 1 ))
  done
  wm_stock_process_seen && return 1
  return 0
}

# wm_show_splash <mod-dir>
# Reference-mod method on firmware 1.4: PNG through the stock splash
# control socket, at the same point as the pre-0.13.0 static
# splash (stock stopped, before direct stock launch).
# 0.3.14/0.3.15 diagnosis of the 0.13.0 hardware result (Yes answered,
# no boot logo, straight to stock A01): the animated sequence
# ran detached, so wm_show_splash returned at once and the
# supervisor launched stock immediately; stock taking the
# display races/overwrites any frames still being sent. The
# first-boot marker was also created before the first frame,
# a control failure broke the sequence with no static fallback
# despite the old comment, and the only log lines could not
# distinguish socket-absent, control failure, or frames sent.
# No repo evidence shows the static splash was ever seen on
# hardware either; it was method-aligned only. Root cause is
# therefore not proven in the VM.
# 0.3.14 fix, safest bounded form: sequence synchronously at
# the static-splash point under one total budget (default 5s,
# per-frame control timeout 1s), hold the final frame briefly
# inside that budget, fall back to the static PNG on any
# failure, consume the first-boot marker only after an attempt
# with the socket present, briefly wait for the socket to
# appear, and log one explicit result line per attempt. Stock
# launch is delayed by at most the budget plus the socket
# wait, and only while the splash route answers; failure never
# blocks stock (callers use || true). Frame replacement and
# visibility on hardware remain a check, not a claim.
# wm_splash_ctl_once <ctl> <png> <timeout> <keep|drop> <mod-dir> <label> [wait|nowait]
# One bounded az0x-splashctl call. Hardware evidence (0.3.15):
# frame00 showed, frame01 + retry + static fallback all rc=1, 1/26
# frames, stderr discarded, every call was --drop --wait.
# az0x-splashctl help (hardware) offers --keep (default) / --drop
# and --nowait / --wait. 0.3.16 design: animated frames use --keep
# --wait so splash ownership is held across the sequence; the final
# frame (or the static fallback) uses --drop --wait to release
# ownership at the end. No other release command is known from repo
# evidence, so --drop on the last shown image is the bounded
# release. 0.3.17: stdout+stderr are captured per call and the
# FULL sanitized output (bounded to 2000 chars, newlines folded)
# is logged with rc/frame/mode/wait; the 0.3.16 first-line-only
# log kept only a useless banner. On a frame failure a bounded
# pacing/ownership probe ladder runs inside the same budget:
# longer delay + same mode + --wait, then --keep --nowait, then
# --drop --wait. Stock launch never depends on splash success.
wm_splash_ctl_once() {
  _ctl=$1; _png=$2; _timeout=${3:-1}; _mode=${4:-drop}
  _logdir=${5:-}; _label=${6:-splash}; _waitmode=${7:-wait}
  case "$_mode" in keep) _flag=--keep ;; *) _flag=--drop ;; esac
  case "$_waitmode" in nowait) _wflag=--nowait ;; *) _wflag=--wait ;; esac
  _out="${TMPDIR:-/tmp}/wingman-splash-ctl.$$.out"
  : > "$_out" 2>/dev/null || _out=/dev/null
  "$_ctl" show-image "$_flag" "$_wflag" "$_png" </dev/null >"$_out" 2>&1 &
  _sp=$!
  ( sleep "$_timeout"; kill "$_sp" 2>/dev/null ) &
  _sg=$!
  wait "$_sp" 2>/dev/null; _rc=$?
  kill "$_sg" 2>/dev/null; wait "$_sg" 2>/dev/null
  _full=""
  if [ "$_out" != "/dev/null" ]; then
    _full=$(tr -cd '\11\12\40-\176' < "$_out" 2>/dev/null \
      | tr '\t' ' ' | awk 'NR>1{printf " | "} {printf "%s", $0}' \
      | cut -c1-2000)
    rm -f "$_out" 2>/dev/null
  fi
  [ -n "$_full" ] || _full="(none)"
  if [ -n "$_logdir" ]; then
    wm_log "$_logdir" "splash 0.3.69 ctl label=$_label mode=$_flag wait=$_wflag frame=$(basename "$_png") rc=$_rc output=[$_full]"
  fi
  return "$_rc"
}
# wm_splash_static <mod-dir> <ctl> <png> <label>: one bounded
# static show with --drop (releases splash ownership) and an
# explicit result log line. Returns the control exit code
# (1 when the PNG is missing).
wm_splash_static() {
  if [ ! -f "$3" ]; then
    wm_log "$1" "splash 0.3.69 result=not-shown reason=png-missing label=$4 png=$3"
    return 1
  fi
  wm_splash_ctl_once "$2" "$3" "${WINGMAN_SPLASH_TIMEOUT_SECONDS:-2}" \
    drop "$1" "$4"
  _ss_rc=$?
  wm_log "$1" "splash 0.3.69 result=static label=$4 rc=$_ss_rc png=$3"
  return "$_ss_rc"
}
wm_show_splash() {
  _sp_dir=$1
  _sp_png=${WINGMAN_SPLASH_PNG:-$_sp_dir/wingman-splash.png}
  _sp_frames=${WINGMAN_SPLASH_FRAMES:-$_sp_dir/splash-frames}
  _sp_socket=${WINGMAN_SPLASH_SOCKET:-/run/az0x-splash-control}
  _sp_ctl=${WINGMAN_SPLASH_CTL:-/usr/bin/az0x-splashctl}
  _sp_marker=${WINGMAN_SPLASH_MARKER:-/run/wingman-splash-animated.done}
  _sp_start=$(date +%s)
  _sp_sock=absent
  [ -S "$_sp_socket" ] && _sp_sock=present
  [ "${WINGMAN_SPLASH_FORCE:-0}" = "1" ] && _sp_sock=forced
  _sp_mark=absent
  [ -e "$_sp_marker" ] && _sp_mark=present
  wm_log "$_sp_dir" "splash 0.3.69 attempt socket=$_sp_sock path=$_sp_socket ctl=$_sp_ctl png=$_sp_png frames=$_sp_frames marker=$_sp_mark"
  if [ ! -x "$_sp_ctl" ]; then
    wm_log "$_sp_dir" "splash 0.3.69 result=not-shown reason=ctl-not-executable ctl=$_sp_ctl"
    return 1
  fi
  if [ "$_sp_sock" = "absent" ]; then
    _sp_wait=${WINGMAN_SPLASH_SOCKET_WAIT_SECONDS:-1}
    case "$_sp_wait" in ''|*[!0-9]*) _sp_wait=1 ;; esac
    _sp_deadline=$(( _sp_start + _sp_wait ))
    while [ ! -S "$_sp_socket" ] && [ "$(date +%s)" -lt "$_sp_deadline" ]; do
      sleep 0.1 2>/dev/null || sleep 1
    done
    if [ -S "$_sp_socket" ]; then
      _sp_sock=present-after-wait
    else
      # Marker deliberately not consumed: a later call this
      # boot (stock restart) may find the socket present.
      wm_log "$_sp_dir" "splash 0.3.69 result=not-shown reason=socket-absent waited=$(( $(date +%s) - _sp_start ))s path=$_sp_socket"
      return 1
    fi
  fi
  if [ "${WINGMAN_SPLASH_ANIMATE:-1}" = "1" ] && [ ! -e "$_sp_marker" ] && \
     [ -f "$_sp_frames/frame-00.png" ] && [ -f "$_sp_frames/frame-25.png" ]; then
    _sp_budget=${WINGMAN_SPLASH_BUDGET_SECONDS:-8}
    case "$_sp_budget" in ''|*[!0-9]*|0) _sp_budget=5 ;; esac
    _sp_deadline=$(( $(date +%s) + _sp_budget ))
    _sp_total=0
    for _sp_frame in "$_sp_frames"/frame-*.png; do
      [ -f "$_sp_frame" ] && _sp_total=$(( _sp_total + 1 ))
    done
    _sp_sent=0; _sp_first_rc=none; _sp_last_rc=0; _sp_index=0
    for _sp_frame in "$_sp_frames"/frame-*.png; do
      [ -f "$_sp_frame" ] || continue
      _sp_index=$(( _sp_index + 1 ))
      [ "$(date +%s)" -lt "$_sp_deadline" ] || break
      # --keep for every frame except the last, which releases
      # ownership with --drop. Retry keeps the same mode.
      if [ "$_sp_index" -ge "$_sp_total" ]; then _sp_mode=drop; else _sp_mode=keep; fi
      wm_splash_ctl_once "$_sp_ctl" "$_sp_frame" 2 "$_sp_mode" \
        "$_sp_dir" "frame-$_sp_index/$_sp_total"
      _sp_last_rc=$?
      if [ "$_sp_last_rc" -ne 0 ]; then
        # Bounded pacing/ownership probe ladder (0.3.17), all
        # inside the total budget, full output logged per call:
        # a. longer delay, same mode, --wait
        # b. --keep --nowait
        # c. --drop --wait (releases ownership; later frames
        #    re-acquire with --keep if this succeeds)
        wm_log "$_sp_dir" "splash 0.3.69 frame-probe frame=$_sp_frame rc=$_sp_last_rc sent=$_sp_sent/$_sp_total ladder=delay-wait,keep-nowait,drop-wait"
        sleep 0.5 2>/dev/null || sleep 1
        if [ "$(date +%s)" -lt "$_sp_deadline" ]; then
          wm_splash_ctl_once "$_sp_ctl" "$_sp_frame" 2 "$_sp_mode" \
            "$_sp_dir" "frame-$_sp_index/$_sp_total-probe-delay" wait
          _sp_last_rc=$?
        fi
        if [ "$_sp_last_rc" -ne 0 ] && [ "$(date +%s)" -lt "$_sp_deadline" ]; then
          sleep 0.25 2>/dev/null || true
          wm_splash_ctl_once "$_sp_ctl" "$_sp_frame" 2 keep \
            "$_sp_dir" "frame-$_sp_index/$_sp_total-probe-nowait" nowait
          _sp_last_rc=$?
        fi
        if [ "$_sp_last_rc" -ne 0 ] && [ "$(date +%s)" -lt "$_sp_deadline" ]; then
          sleep 0.25 2>/dev/null || true
          wm_splash_ctl_once "$_sp_ctl" "$_sp_frame" 2 drop \
            "$_sp_dir" "frame-$_sp_index/$_sp_total-probe-drop" wait
          _sp_last_rc=$?
        fi
      fi
      [ "$_sp_sent" -eq 0 ] && [ "$_sp_index" -eq 1 ] && _sp_first_rc=$_sp_last_rc
      [ "$_sp_last_rc" -eq 0 ] || break
      _sp_sent=$(( _sp_sent + 1 ))
      # Pacing between frames only, inside the total budget.
      if [ "$_sp_index" -lt "$_sp_total" ]; then
        sleep "${WINGMAN_SPLASH_FRAME_DELAY:-0.09}" 2>/dev/null || true
      fi
    done
    # Attempt with socket present is consumed, success or not,
    # so stock restarts this boot use the quick static path.
    : > "$_sp_marker" 2>/dev/null || true
    if [ "$_sp_sent" -gt 0 ]; then
      if [ "$_sp_sent" -lt "$_sp_total" ]; then
        # Incomplete sequence still holds ownership (--keep):
        # static fallback with --drop releases it.
        wm_splash_static "$_sp_dir" "$_sp_ctl" "$_sp_png" animated-incomplete-fallback || true
      else
        _sp_hold=${WINGMAN_SPLASH_HOLD_SECONDS:-1}
        _sp_remain=$(( _sp_deadline - $(date +%s) ))
        if [ "$_sp_remain" -gt 0 ]; then
          case "$_sp_hold" in ''|*[!0-9]*) _sp_hold=1 ;; esac
          [ "$_sp_hold" -gt "$_sp_remain" ] && _sp_hold=$_sp_remain
          [ "$_sp_hold" -gt 0 ] && { sleep "$_sp_hold" 2>/dev/null || true; }
        fi
      fi
      wm_log "$_sp_dir" "splash 0.3.69 result=animated frames_sent=$_sp_sent/$_sp_total first_rc=$_sp_first_rc last_rc=$_sp_last_rc socket=$_sp_sock elapsed=$(( $(date +%s) - _sp_start ))s budget=${_sp_budget}s"
      return 0
    fi
    wm_log "$_sp_dir" "splash 0.3.69 result=animated-failed frames_sent=0/$_sp_total first_rc=$_sp_first_rc last_rc=$_sp_last_rc socket=$_sp_sock elapsed=$(( $(date +%s) - _sp_start ))s"
    wm_splash_static "$_sp_dir" "$_sp_ctl" "$_sp_png" animated-failed-fallback
    return $?
  fi
  wm_splash_static "$_sp_dir" "$_sp_ctl" "$_sp_png" static
  return $?
}

# wm_protect_temp_project <mod-dir>
# Reference-mod method: move stock temp project to WingmanQOL's own
# temp folder and put a small decoy project in the stock place,
# so a plain stock boot cannot delete mod-only samples.
# Fail-closed: without a decoy asset nothing is moved.
# Deviation flagged (0.10.0): the authored decoy was rejected
# by stock on hardware 13 Dec 2026 (Error loading project), so
# protection is INACTIVE by default and only runs when
# WINGMAN_DECOY_PROTECTION=1 is set explicitly after a valid
# decoy is proven in a throwaway test. WINGMAN_STOCKTEMP=1
# also skips, as before. Stock temp is left untouched.
wm_protect_temp_project() {
  _dir=$1
  _stock_tp=${WINGMAN_STOCK_TEMP_DIR:-/data/TempProjects}
  _our_tp=${WINGMAN_OUR_TEMP_DIR:-/data/WingmanQOLTemps}
  _decoy=${WINGMAN_DECOY_XPJ:-$_dir/wingman-decoy.xpj}
  WINGMAN_TEMP_PROJECT_DIR=""
  if [ "${WINGMAN_STOCKTEMP:-0}" = "1" ]; then
    wm_log "$_dir" "temp project protection skipped by WINGMAN_STOCKTEMP=1"
    return 0
  fi
  if [ "${WINGMAN_DECOY_PROTECTION:-0}" != "1" ]; then
    wm_log "$_dir" "temp project protection inactive by default (authored decoy rejected on hardware 13 Dec 2026); stock temp left untouched"
    return 0
  fi
  if [ "${WINGMAN_DECOY_PROVEN:-0}" != "1" ]; then
    wm_log "$_dir" "temp project protection refused: decoy not proven in a throwaway hardware test (tools/decoy-proof.py); stock temp left untouched"
    return 0
  fi
  if [ ! -f "$_decoy" ]; then
    wm_log "$_dir" "temp project protection inactive: decoy asset missing $_decoy; stock temp left untouched"
    return 1
  fi
  if [ ! -d "$_our_tp" ] && [ -f "$_stock_tp/Temp-Project.xpj" ]; then
    if mv "$_stock_tp" "$_our_tp" 2>/dev/null; then
      wm_log "$_dir" "temp project moved to $_our_tp"
    else
      wm_log "$_dir" "temp project move failed; stock temp left in place"
      return 1
    fi
  fi
  if [ -d "$_our_tp" ] && [ ! -f "$_stock_tp/Temp-Project.xpj" ]; then
    if mkdir -p "$_stock_tp/Temp-Project_[ProjectData]" 2>/dev/null && \
       cp "$_decoy" "$_stock_tp/.Temp-Project.xpj.new" 2>/dev/null && \
       mv "$_stock_tp/.Temp-Project.xpj.new" "$_stock_tp/Temp-Project.xpj" 2>/dev/null; then
      sync 2>/dev/null || true
      wm_log "$_dir" "decoy temp project installed in $_stock_tp"
    else
      wm_log "$_dir" "decoy temp project install failed"
      return 1
    fi
  fi
  [ -d "$_our_tp" ] && WINGMAN_TEMP_PROJECT_DIR=$_our_tp
  export WINGMAN_TEMP_PROJECT_DIR
  return 0
}

# wm_default_on_mode <settings-file> <key-regex>
# Echoes on, off, or invalid. Default-on features (capture
# preload and USB MAC pinning set the precedent): installs
# preserve the existing settings.conf, which predates new
# keys, so an absent key or true means on, false is the only
# off switch, and any other value fails closed (off) instead
# of guessing.
wm_default_on_mode() {
  _value=$(wm_setting_value "$1" "$2")
  case "$_value" in
    ''|true) echo on ;;
    false) echo off ;;
    *) echo invalid ;;
  esac
}
# Ask-once (0.3.32): relaunched stock does not re-ask the
# autorun question; helper.ask_once=false turns it off and
# the second prompt returns (answer No, duplicate guard).
# autorun.sh itself is never renamed/hidden/touched.
wm_ask_once_mode() { wm_default_on_mode "$1" 'helper\.ask_once'; }
# Helper popup-read (0.3.32 crash fix): read-only committed-
# popup following, claimed popups only, fail-closed unknown.
# DEFAULT OFF until hardware proof passes: the 0.3.28 armed
# route crashed stock at startup (double prompt via plain-
# stock fallback; popup_read=false isolation booted clean).
# Only an explicit helper.popup_read=true opts in for a proof
# boot; absent, false, or any other value is off. The helper
# re-checks the firmware fingerprint and the capture-site
# instruction word before arming anything.
wm_explicit_on_mode() {
  _value=$(wm_setting_value "$1" "$2")
  case "$_value" in
    true) echo on ;;
    ''|false) echo off ;;
    *) echo invalid ;;
  esac
}
wm_popup_read_mode() { wm_explicit_on_mode "$1" 'helper\.popup_read'; }

# wm_stock_env_synth <mod-dir>
# Sets _synth/_enable from explicit surface arming settings.
# General arming (0.10.0): helper.enabled=true AND
# helper.synthetic_surface=true. Legacy B2 arming
# (helper.synthetic_b2=true AND helper.b2_note=13) also arms
# the general path, because B2 is one of the measured controls
# and Kramer's card already carries those settings; the log
# says which route armed it. Anything else stays off.
wm_stock_env_synth() {
  _synth=0; _enable=0
  _arm_enabled=$(wm_setting_value "$1/settings.conf" 'helper\.enabled')
  _arm_surface=$(wm_setting_value "$1/settings.conf" 'helper\.synthetic_surface')
  _arm_synth=$(wm_setting_value "$1/settings.conf" 'helper\.synthetic_b2')
  _arm_note=$(wm_setting_value "$1/settings.conf" 'helper\.b2_note')
  if [ "$_arm_enabled" = "true" ] && [ "$_arm_surface" = "true" ]; then
    _synth=1; _enable=1
    wm_log "$1" "helper synthetic surface armed by settings (measured identities, one action, trigger file)"
  elif [ "$_arm_enabled" = "true" ] && [ "$_arm_synth" = "true" ] && \
     [ "$_arm_note" = "13" ]; then
    _synth=1; _enable=1
    wm_log "$1" "helper synthetic surface armed by legacy B2 settings (note 13 channel 1, measured identities, trigger file)"
  else
    wm_log "$1" "helper synthetic surface off (settings do not explicitly arm it) settings=$1/settings.conf parsed enabled=[$_arm_enabled] synthetic_surface=[$_arm_surface] synthetic_b2=[$_arm_synth] b2_note=[$_arm_note]"
  fi
}

# wm_launch_stock_direct <mod-dir> <stock-app> <preload>
#   <capture-log> <firmware> <hash>
# Reference-mod method: bare stock binary direct, setarch -R, stack
# limit 1 MB, MALLOC_ARENA_MAX=1, LD_PRELOAD in its environment,
# foreground, exit code returned to supervisor loop.
wm_launch_stock_direct() {
  _dir=$1; _app=$2; _preload=$3; _caplog=$4; _fw=$5; _hash=$6
  _surface=$(wm_resolve_surface_path || echo auto)
  wm_log "$_dir" "helper capture surface resolved by name: $_surface"
  wm_stock_env_synth "$_dir"
  # Ask-once (0.3.32): default on when the key is absent
  # (preserved settings.conf predates it); false or an invalid
  # value is off. Only this relaunched stock process gets the
  # flag -- the boot stock that asked first, and the plain
  # fallback below, never do. The helper re-checks the firmware
  # fingerprint before acting.
  _ask_once_mode=$(wm_ask_once_mode "$_dir/settings.conf")
  _ask_once=0; [ "$_ask_once_mode" = "on" ] && _ask_once=1
  _popup_read_mode=$(wm_popup_read_mode "$_dir/settings.conf")
  _popup_read=0; [ "$_popup_read_mode" = "on" ] && _popup_read=1
  _power_evdev_path=$(wm_setting_value "$_dir/settings.conf" 'helper\.power_evdev_path' || echo "")
  [ -n "$_power_evdev_path" ] || _power_evdev_path=/dev/input/event0
  _power_evdev_match=$(wm_setting_value "$_dir/settings.conf" 'helper\.power_evdev_match' || echo "")
  [ -n "$_power_evdev_match" ] || _power_evdev_match=1:116:1
  wm_log "$_dir" "ask-once mode=$_ask_once_mode env=$_ask_once (helper.ask_once; absent/true=on, false/invalid=off; autorun.sh untouched) popup-read mode=$_popup_read_mode env=$_popup_read (helper.popup_read; default off until hardware proof, explicit true only opts in, absent/false/invalid=off; read-only claimed popups, fail-closed unknown) power-evdev path=$_power_evdev_path match=$_power_evdev_match"
  rm -f /tmp/wingman-helper-trigger 2>/dev/null || true
  wm_log "$_dir" "direct launch bare stock binary cmd=$_app setarch=-R preload=$_preload synthetic_surface=$_synth ask_once=$_ask_once"
  ( ulimit -s 1024 2>/dev/null || true
    LD_PRELOAD="$_preload" MALLOC_ARENA_MAX=1 \
    WINGMAN_HELPER_CAPTURE=1 WINGMAN_HELPER_CAPTURE_LOG="$_caplog" \
    WINGMAN_HELPER_ENABLE="$_enable" WINGMAN_HELPER_SYNTH_B2="$_synth" \
    WINGMAN_HELPER_SYNTH_SURFACE="$_synth" \
    WINGMAN_HELPER_ASK_ONCE="$_ask_once" \
    WINGMAN_HELPER_POPUP_READ="$_popup_read" \
    WINGMAN_POWER_EVDEV_PATH="$_power_evdev_path" \
    WINGMAN_POWER_EVDEV_MATCH="$_power_evdev_match" \
    WINGMAN_HELPER_B2_NOTE=13 WINGMAN_HELPER_B2_CHANNEL=0 \
    WINGMAN_HELPER_TRIGGER_PATH=/tmp/wingman-helper-trigger \
    WINGMAN_HELPER_SURFACE_PATH="$_surface" \
    WINGMAN_TEMP_PROJECT_DIR="${WINGMAN_TEMP_PROJECT_DIR:-}" \
    WINGMAN_CARD_ROOT="${WINGMAN_CARD_ROOT:-}" WINGMAN_MOD_DIR="$_dir" \
    WINGMAN_FIRMWARE="$_fw" WINGMAN_STOCK_BINARY_HASH="$_hash" \
    exec "${WINGMAN_SETARCH:-setarch}" -R -- "$_app" )
}

# wm_launch_stock_plain <mod-dir> <stock-app>
# Reference-mod fallback method as directed: supervisor's own launch
# of the bare stock binary, setarch -R, no preload/helper env.
wm_launch_stock_plain() {
  _dir=$1; _app=$2
  wm_log "$_dir" "plain stock own launch bare binary cmd=$_app setarch=-R preload=none"
  ( ulimit -s 1024 2>/dev/null || true
    unset LD_PRELOAD WINGMAN_HELPER_CAPTURE WINGMAN_HELPER_CAPTURE_LOG \
      WINGMAN_HELPER_ENABLE WINGMAN_HELPER_SYNTH_B2 \
      WINGMAN_HELPER_SYNTH_SURFACE \
      WINGMAN_HELPER_ASK_ONCE WINGMAN_HELPER_REBOOT_B2 \
      WINGMAN_HELPER_POPUP_READ \
      WINGMAN_POWER_EVDEV_PATH \
      WINGMAN_POWER_EVDEV_MATCH \
      WINGMAN_HELPER_B2_NOTE WINGMAN_HELPER_B2_CHANNEL \
      WINGMAN_HELPER_TRIGGER_PATH WINGMAN_HELPER_SURFACE_PATH
    WINGMAN_CARD_ROOT="${WINGMAN_CARD_ROOT:-}" WINGMAN_MOD_DIR="$_dir" \
    MALLOC_ARENA_MAX=1 exec "${WINGMAN_SETARCH:-setarch}" -R -- "$_app" )
}

# wm_supervise_plain_stock <mod-dir> <stock-app>
# Own-launch plain stock loop (helper off / fallback). Restart
# plain stock on exit; WINGMAN_PLAIN_RUN_LIMIT caps runs in tests.
wm_supervise_plain_stock() {
  _dir=$1; _app=$2; _runs=0
  _limit=${WINGMAN_PLAIN_RUN_LIMIT:-0}
  if [ "${WINGMAN_DRY_RUN:-0}" = "1" ]; then
    echo "dry-run: would own-launch plain bare stock binary with setarch -R, no preload"
    wm_log "$_dir" "dry-run: plain stock own-launch plan"
    return 0
  fi
  wm_system_shutting_down && { wm_log "$_dir" "shutdown in progress; plain stock not launched"; return 0; }
  if wm_stock_process_seen; then wm_log "$_dir" "stock already running; refusing duplicate plain launch"; return 0; fi
  wm_show_splash "$_dir" || true
  while :; do
    _start=$(date +%s)
    wm_launch_stock_plain "$_dir" "$_app"
    _rc=$?
    _dur=$(( $(date +%s) - _start ))
    mkdir -p "$_dir/logs" 2>/dev/null
    printf '%s plain-exit rc=%s duration=%ss\n' \
      "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" "$_rc" "$_dur" \
      >> "$_dir/logs/last-exit.log"
    wm_log "$_dir" "plain stock exited rc=$_rc duration=${_dur}s"
    if wm_system_shutting_down || [ "$_rc" -eq 0 ]; then wm_log "$_dir" "intentional/shutdown plain stock exit rc=$_rc; not relaunching, no splash"; return 0; fi
    _runs=$(( _runs + 1 ))
    if [ "$_dur" -lt 120 ]; then _short=$(( ${_short:-0} + 1 )); else _short=0; fi
    if [ "${_short:-0}" -ge 5 ]; then wm_log "$_dir" "plain stock short-run cap reached; stopping relaunch loop"; return "$_rc"; fi
    if wm_stock_process_seen; then wm_log "$_dir" "another stock already running; refusing duplicate plain restart"; return 0; fi
    if [ "$_limit" -gt 0 ] 2>/dev/null && [ "$_runs" -ge "$_limit" ]; then
      return "$_rc"
    fi
    wm_show_splash "$_dir" || true
    sleep 1
  done
}

# wm_supervise_stock_loop <mod-dir> <service> <stock-app>
#   <wait> <preload> <capture-log> <firmware> <hash>
# Reference-mod method: stop stock service, splash, temp decoy
# protection, direct bare-binary launch with helper, restart
# with helper on exit, two short runs (<120s) fall back to
# supervisor own-launch plain stock, exits to last-exit.log.
wm_supervise_stock_loop() {
  _dir=$1; _svc=$2; _app=$3; _wait=$4; _preload=$5; _caplog=$6; _fw=$7; _hash=$8
  _threshold=${WINGMAN_SHORT_RUN_SECONDS:-120}
  _max=${WINGMAN_MAX_SHORT_RUNS:-2}
  _count=0
  if ! wm_stop_stock_wait "$_dir" "$_svc" "$_wait"; then
    wm_log "$_dir" "stock still running after stop wait; refusing duplicate direct launch (duplicate guard)"
    return 0
  fi
  wm_system_shutting_down && { wm_log "$_dir" "shutdown in progress; stock not launched"; return 0; }
  wm_show_splash "$_dir" || true
  wm_protect_temp_project "$_dir" || true
  while :; do
    _start=$(date +%s)
    wm_launch_stock_direct "$_dir" "$_app" "$_preload" "$_caplog" "$_fw" "$_hash"
    _rc=$?
    _dur=$(( $(date +%s) - _start ))
    mkdir -p "$_dir/logs" 2>/dev/null
    printf '%s exit rc=%s duration=%ss threshold=%ss\n' \
      "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" "$_rc" "$_dur" "$_threshold" \
      >> "$_dir/logs/last-exit.log"
    wm_log "$_dir" "stock exited rc=$_rc duration=${_dur}s"
    if wm_system_shutting_down || [ "$_rc" -eq 0 ]; then wm_log "$_dir" "intentional/shutdown stock exit rc=$_rc; not relaunching, no splash"; return 0; fi
    _count=$(wm_next_short_count "$_count" "$_dur" "$_threshold")
    if wm_should_fallback "$_count" "$_max"; then
      wm_log "$_dir" "two short runs fallback to plain stock own launch"
      wm_supervise_plain_stock "$_dir" "$_app"
      return $?
    fi
    if wm_stock_process_seen; then wm_log "$_dir" "another stock process already running; refusing duplicate restart"; return 0; fi
    wm_log "$_dir" "restarting stock with helper (short count $_count)"
    wm_show_splash "$_dir" || true
    sleep 1
  done
}

# --- USB gadget MAC pinning (0.11.0; Kramer directed 14 Dec
# 2026 to move back to pinning on after three measured wedge
# boots with pinning off) ---
# Reference-mod method: bind-mount a modified gadget scheme, refuse
# while the MPC app runs, restart the gadget once early before
# stock launch, verify, failure returns to the stock scheme.
# Deviation flagged: Reference-mod scheme change is for channel mask /
# sample rate and does not document pinning dev_addr; Wingman
# patches only dev_addr, for MAC stability. Stock host_addr is
# already fixed across boots and is preserved/logged, not changed.

# wm_valid_mac <mac>: locally administered unicast only, so the
# fixed address can never collide with a factory-burned address.
wm_valid_mac() {
  case "$1" in
    [0-9a-fA-F][0-9a-fA-F]:[0-9a-fA-F][0-9a-fA-F]:[0-9a-fA-F][0-9a-fA-F]:[0-9a-fA-F][0-9a-fA-F]:[0-9a-fA-F][0-9a-fA-F]:[0-9a-fA-F][0-9a-fA-F]) ;;
    *) return 1 ;;
  esac
  _first=$(printf '%s' "$1" | cut -c1-2)
  _n=$(printf '%d' "0x$_first" 2>/dev/null) || return 1
  [ $(( _n & 1 )) -eq 0 ] && [ $(( _n & 2 )) -eq 2 ]
}

# wm_gadget_identities [gadget-root]
# Echoes "gadget=<path> dev_addr=<mac> host_addr=<mac> ifname=<n>"
# from the first ncm.* function in configfs; values may be empty.
wm_gadget_identities() {
  _root=${1:-${WINGMAN_GADGET_ROOT:-/sys/kernel/config/usb_gadget}}
  for _g in "$_root"/*; do
    [ -d "$_g/functions" ] || continue
    for _fn in "$_g/functions"/ncm.*; do
      [ -d "$_fn" ] || continue
      _dev=$(cat "$_fn/dev_addr" 2>/dev/null | tr 'A-F' 'a-f' | tr -d ' \r')
      _host=$(cat "$_fn/host_addr" 2>/dev/null | tr 'A-F' 'a-f' | tr -d ' \r')
      _if=$(cat "$_fn/ifname" 2>/dev/null | tr -d ' \r')
      echo "gadget=$_g dev_addr=${_dev:-unknown} host_addr=${_host:-unknown} ifname=${_if:-unknown}"
      return 0
    done
  done
  echo "gadget=unknown dev_addr=unknown host_addr=unknown ifname=unknown"
  return 1
}

# wm_find_gadget_scheme
# Echoes the stock gadget scheme file. Explicit config wins
# (GADGET_SCHEME in supervisor.conf / WINGMAN_GADGET_SCHEME);
# otherwise candidate scheme directories are searched for a
# file naming the ac50 gadget / a .scheme file that mentions
# ncm, dev_addr or host_addr. Fails closed with no output when
# nothing matches: the caller leaves the stock scheme alone
# and capture.txt lists the candidate directories for the
# next evidence round.
wm_find_gadget_scheme() {
  _explicit=${WINGMAN_GADGET_SCHEME:-${GADGET_SCHEME:-}}
  if [ -n "$_explicit" ]; then
    [ -f "$_explicit" ] && { echo "$_explicit"; return 0; }
    return 1
  fi
  _dirs=${WINGMAN_GADGET_SCHEME_DIRS:-/usr/share/az0x-usb-gadget:/usr/lib/az0x-usb-gadget:/etc/az0x-usb-gadget:/usr/share/usb-gadget:/etc/usb-gadget:/usr/share/az0x:/etc/az0x}
  _oldifs=$IFS; IFS=:
  for _d in $_dirs; do
    IFS=$_oldifs
    [ -d "$_d" ] || { IFS=:; continue; }
    for _f in $(find "$_d" -maxdepth 2 -type f \
        \( -name '*ac50*' -o -name '*.scheme' -o -name '*gadget*' \) \
        2>/dev/null | sort); do
      if grep -q -i -E 'ncm|dev_addr|host_addr' "$_f" 2>/dev/null; then
        echo "$_f"
        return 0
      fi
    done
    IFS=:
  done
  IFS=$_oldifs
  return 1
}

# wm_patch_scheme_dev_addr <stock-scheme> <modified-out> <mac>
# Copies the scheme patching only dev_addr. Handles
# dev_addr=MAC, dev_addr: MAC, "dev_addr": "MAC", dev_addr MAC,
# and a quoted placeholder value. With no dev_addr entry, inserts
# one after the host_addr line in the same style as that line.
# The real stock scheme is libconfig style, for example:
#   host_addr = "@@MAC_ADDRESS@@";
# so the inserted line must be, with the same indentation:
#   dev_addr = "02:57:51:4d:50:43";
# Inserting a bare dev_addr=MAC line there made the gadget setup
# program reject the whole modified scheme on hardware in
# 0.11.0, so pinning never actually happened on that boot.
# Fails closed when neither anchor exists or the result lacks
# the fixed MAC.
wm_patch_scheme_dev_addr() {
  _src=$1; _dst=$2; _mac=$3
  [ -f "$_src" ] || return 1
  sed -E \
    -e "s/(\"?dev_addr\"?[[:space:]]*[:=][[:space:]]*\"?)[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}/\1$_mac/g" \
    -e "s/(dev_addr[[:space:]]+)[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}/\1$_mac/g" \
    -e "s/(dev_addr[[:space:]]*=[[:space:]]*\")[^\"]*\"/\1$_mac\"/g" \
    "$_src" > "$_dst" 2>/dev/null || return 1
  if ! grep -q -i "dev_addr[^0-9A-Fa-f]*$_mac" "$_dst" 2>/dev/null; then
    if grep -q -E '^[[:space:]]*"?host_addr"?[[:space:]]*[:=]' "$_src" 2>/dev/null; then
      awk -v mac="$_mac" '
        { print }
        !done && $0 ~ /^[[:space:]]*"?host_addr"?[[:space:]]*[:=]/ {
          match($0, /^[[:space:]]*/)
          indent = substr($0, 1, RLENGTH)
          if ($0 ~ /"host_addr"[[:space:]]*:/)
            print indent "\"dev_addr\": \"" mac "\","
          else if ($0 ~ /host_addr[[:space:]]*=[[:space:]]*"/)
            print indent "dev_addr = \"" mac "\";"
          else
            print "dev_addr=" mac
          done=1 }' "$_src" > "$_dst" 2>/dev/null \
        || return 1
    fi
  fi
  grep -q -i "dev_addr[^0-9A-Fa-f]*$_mac" "$_dst" 2>/dev/null
}

# wm_fixed_mac_mode <settings-file>
# Echoes on, off, or invalid. Pinning is the shipped default:
# an absent usb.fixed_mac key and usb.fixed_mac=true both mean
# on, usb.fixed_mac=false is the only off switch, and any other
# value fails closed instead of guessing.
wm_fixed_mac_mode() { wm_default_on_mode "$1" 'usb\.fixed_mac'; }

# wm_wedge_evidence <mod-dir> <mode> <result> <fixed> [identities]
# One plain boot-evidence line for the repeated-reboot wedge
# count. It records the pinning condition and the outcome, but
# it does not claim the wedge is solved; that claim needs ten
# consecutive clean reboots with no replug.
wm_wedge_evidence() {
  _dir=$1; _mode=$2; _result=$3; _fixed=$4; _ids=${5:-$(wm_gadget_identities)}
  wm_log "$_dir" "wedge measurement boot evidence: mac_pinning=$_mode result=$_result fixed_dev_addr=$_fixed identities $_ids"
}

# wm_gadget_mac_stabilize <mod-dir>
# Early, once per boot, before stock launch. Never blocks
# stock: every failure logs, returns to the stock scheme
# (unmount + one gadget restart) and returns non-zero.
wm_gadget_mac_stabilize() {
  _dir=$1
  _mode=$(wm_fixed_mac_mode "$_dir/settings.conf")
  _fixed=$(wm_setting_value "$_dir/settings.conf" 'usb\.dev_addr')
  [ -n "$_fixed" ] || _fixed=${WINGMAN_GADGET_DEV_ADDR:-02:57:51:4d:50:43}
  _fixed=$(printf '%s' "$_fixed" | tr 'A-F' 'a-f')
  if [ "$_mode" = "off" ]; then
    wm_log "$_dir" "gadget MAC pinning off by usb.fixed_mac=false; identities $(wm_gadget_identities)"
    wm_wedge_evidence "$_dir" off off "$_fixed"
    return 0
  fi
  if [ "$_mode" != "on" ]; then
    wm_log "$_dir" "gadget MAC pinning refused: usb.fixed_mac value is invalid; stock scheme untouched"
    wm_wedge_evidence "$_dir" invalid refused-invalid-setting "$_fixed"
    return 1
  fi
  if ! wm_valid_mac "$_fixed"; then
    wm_log "$_dir" "gadget MAC pinning refused: usb.dev_addr=[$_fixed] is not a locally administered unicast MAC; stock scheme untouched"
    wm_wedge_evidence "$_dir" on refused-invalid-address "$_fixed"
    return 1
  fi
  _run=${WINGMAN_RUN_DIR:-/run/wingman-qol}
  if [ -f "$_run/gadget-mac.done" ]; then
    wm_log "$_dir" "gadget MAC pinning already done this boot; identities $(wm_gadget_identities)"
    wm_wedge_evidence "$_dir" on already-done "$_fixed"
    return 0
  fi
  _before=$(wm_gadget_identities)
  wm_log "$_dir" "gadget identities before: $_before fixed_dev_addr=$_fixed"
  case "$_before" in
    *"dev_addr=$_fixed "*)
      wm_log "$_dir" "gadget dev_addr already fixed at $_fixed; no scheme change, no gadget restart"
      wm_wedge_evidence "$_dir" on already-fixed "$_fixed" "$_before"
      mkdir -p "$_run" 2>/dev/null && : > "$_run/gadget-mac.done" 2>/dev/null
      return 0 ;;
  esac
  if wm_stock_process_seen; then
    wm_log "$_dir" "gadget MAC pinning refused while stock app runs (Reference-mod method); stock scheme untouched"
    wm_wedge_evidence "$_dir" on refused-stock-running "$_fixed" "$_before"
    return 1
  fi
  _scheme=$(wm_find_gadget_scheme || echo "")
  if [ -z "$_scheme" ]; then
    wm_log "$_dir" "gadget MAC pinning inactive: stock gadget scheme not found (set GADGET_SCHEME in supervisor.conf); stock scheme fallback, identities $_before"
    wm_wedge_evidence "$_dir" on inactive-scheme-not-found "$_fixed" "$_before"
    return 1
  fi
  mkdir -p "$_run" 2>/dev/null || return 1
  _modified="$_run/gadget-scheme.wingman"
  if ! wm_patch_scheme_dev_addr "$_scheme" "$_modified" "$_fixed"; then
    wm_log "$_dir" "gadget MAC pinning inactive: scheme $_scheme has no patchable dev_addr/host_addr anchor; stock scheme fallback"
    wm_wedge_evidence "$_dir" on inactive-scheme-unpatchable "$_fixed" "$_before"
    return 1
  fi
  _mount=${WINGMAN_MOUNT_CMD:-mount}
  _umount=${WINGMAN_UMOUNT_CMD:-umount}
  _systemctl=${WINGMAN_SYSTEMCTL:-systemctl}
  _svc=${WINGMAN_GADGET_SERVICE:-${GADGET_SERVICE:-az0x-usb-gadget@ac50.service}}
  if ! "$_mount" --bind "$_modified" "$_scheme" 2>/dev/null; then
    wm_log "$_dir" "gadget MAC pinning failed: bind-mount of modified scheme over $_scheme failed; stock scheme fallback"
    wm_wedge_evidence "$_dir" on failed-bind-mount "$_fixed" "$_before"
    return 1
  fi
  wm_log "$_dir" "gadget scheme bind-mounted modified=$_modified over stock=$_scheme; restarting gadget once service=$_svc"
  "$_systemctl" restart "$_svc" 2>/dev/null
  _verify=${WINGMAN_GADGET_VERIFY_SECONDS:-10}
  case "$_verify" in ''|*[!0-9]*) _verify=10 ;; esac
  _elapsed=0
  while :; do
    _after=$(wm_gadget_identities)
    case "$_after" in
      *"dev_addr=$_fixed "*)
        wm_log "$_dir" "gadget identities after: $_after"
        wm_log "$_dir" "gadget MAC pinning verified: dev_addr=$_fixed every boot, single early gadget restart"
        wm_wedge_evidence "$_dir" on verified "$_fixed" "$_after"
        : > "$_run/gadget-mac.done" 2>/dev/null
        return 0 ;;
    esac
    [ "$_elapsed" -ge "$_verify" ] && break
    sleep 1; _elapsed=$(( _elapsed + 1 ))
  done
  wm_log "$_dir" "gadget MAC pinning verify failed after ${_verify}s: identities $_after; returning to stock scheme"
  "$_umount" "$_scheme" 2>/dev/null
  "$_systemctl" restart "$_svc" 2>/dev/null
  _fallback_ids=$(wm_gadget_identities)
  wm_log "$_dir" "gadget stock scheme fallback done; identities $_fallback_ids"
  wm_wedge_evidence "$_dir" on fallback-stock-scheme "$_fixed" "$_fallback_ids"
  return 1
}
