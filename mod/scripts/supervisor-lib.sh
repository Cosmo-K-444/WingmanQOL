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
  while read -r _pin _rel _rest; do
    case "$_pin" in ''|'#'*) continue ;; esac
    [ -f "$_dir/$_rel" ] || return 1
    _actual=$(sha256sum "$_dir/$_rel" | awk '{print $1}')
    [ "$_actual" = "$_pin" ] || return 1
  done < "$_pins"
  return 0
}

# wm_write_allowed <card-root> <absolute-path>
# Writes are allowed only inside <card-root>/WingmanQOL/ or to a
# .wmqol sidecar under the card root. Traversal is refused.
wm_write_allowed() {
  _root=$1
  _path=$2
  case "$_path" in
    *".."*) return 1 ;;
    "$_root"/WingmanQOL/*) return 0 ;;
    "$_root"/*.wmqol) return 0 ;;
    *) return 1 ;;
  esac
}

# wm_log <mod-dir> <message...>  (append under WingmanQOL/logs only)
wm_log() {
  _dir=$1; shift
  mkdir -p "$_dir/logs" 2>/dev/null
  printf '%s %s\n' "$(date '+%Y-%m-%dT%H:%M:%S' 2>/dev/null)" "$*" >> "$_dir/logs/supervisor.log"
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
# control socket, bounded wait so boot never hangs on splash.
wm_show_splash() {
  _dir=$1
  _png=${WINGMAN_SPLASH_PNG:-$_dir/wingman-splash.png}
  _socket=${WINGMAN_SPLASH_SOCKET:-/run/az0x-splash-control}
  _ctl=${WINGMAN_SPLASH_CTL:-/usr/bin/az0x-splashctl}
  if [ -f "$_png" ] && [ -x "$_ctl" ] && \
     { [ -S "$_socket" ] || [ "${WINGMAN_SPLASH_FORCE:-0}" = "1" ]; }; then
    "$_ctl" show-image --drop --wait "$_png" </dev/null >/dev/null 2>&1 &
    _sp=$!
    ( sleep "${WINGMAN_SPLASH_TIMEOUT_SECONDS:-5}"; kill "$_sp" 2>/dev/null ) &
    _sg=$!
    wait "$_sp" 2>/dev/null; _rc=$?
    kill "$_sg" 2>/dev/null; wait "$_sg" 2>/dev/null
    wm_log "$_dir" "splash shown via stock splash control rc=$_rc png=$_png"
    return 0
  fi
  wm_log "$_dir" "splash not shown (png/socket/ctl unavailable) png=$_png socket=$_socket ctl=$_ctl"
  return 1
}

# wm_protect_temp_project <mod-dir>
# Reference-mod method: move stock temp project to WingmanQOL's own
# temp folder and put a small decoy project in the stock place,
# so a plain stock boot cannot delete mod-only samples.
# Fail-closed: without a decoy asset nothing is moved.
# Deviation flagged: no independently created valid empty
# 1.4.0.8 decoy .xpj is shipped yet, and the helper does not
# yet reopen the protected temp project, so protection stays
# inactive until both exist (see PINNING-EVIDENCE-PLAN.md).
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

# wm_stock_env_synth <mod-dir>
# Sets _synth/_enable from explicit measured B2 arming settings.
wm_stock_env_synth() {
  _synth=0; _enable=0
  _arm_enabled=$(wm_setting_value "$1/settings.conf" 'helper\.enabled')
  _arm_synth=$(wm_setting_value "$1/settings.conf" 'helper\.synthetic_b2')
  _arm_note=$(wm_setting_value "$1/settings.conf" 'helper\.b2_note')
  if [ "$_arm_enabled" = "true" ] && [ "$_arm_synth" = "true" ] && \
     [ "$_arm_note" = "13" ]; then
    _synth=1; _enable=1
    wm_log "$1" "helper synthetic B2 armed by settings (note 13 channel 1, single press, trigger file)"
  else
    wm_log "$1" "helper synthetic B2 off (settings do not explicitly arm measured note 13) settings=$1/settings.conf parsed enabled=[$_arm_enabled] synthetic_b2=[$_arm_synth] b2_note=[$_arm_note]"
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
  rm -f /tmp/wingman-helper-trigger 2>/dev/null || true
  wm_log "$_dir" "direct launch bare stock binary cmd=$_app setarch=-R preload=$_preload synthetic_b2=$_synth"
  ( ulimit -s 1024 2>/dev/null || true
    LD_PRELOAD="$_preload" MALLOC_ARENA_MAX=1 \
    WINGMAN_HELPER_CAPTURE=1 WINGMAN_HELPER_CAPTURE_LOG="$_caplog" \
    WINGMAN_HELPER_ENABLE="$_enable" WINGMAN_HELPER_SYNTH_B2="$_synth" \
    WINGMAN_HELPER_B2_NOTE=13 WINGMAN_HELPER_B2_CHANNEL=0 \
    WINGMAN_HELPER_TRIGGER_PATH=/tmp/wingman-helper-trigger \
    WINGMAN_HELPER_SURFACE_PATH="$_surface" \
    WINGMAN_TEMP_PROJECT_DIR="${WINGMAN_TEMP_PROJECT_DIR:-}" \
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
      WINGMAN_HELPER_B2_NOTE WINGMAN_HELPER_B2_CHANNEL \
      WINGMAN_HELPER_TRIGGER_PATH WINGMAN_HELPER_SURFACE_PATH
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
    _runs=$(( _runs + 1 ))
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
  wm_stop_stock_wait "$_dir" "$_svc" "$_wait" || wm_log "$_dir" "WARNING stock still seen after stop wait; direct launch anyway"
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
    _count=$(wm_next_short_count "$_count" "$_dur" "$_threshold")
    if wm_should_fallback "$_count" "$_max"; then
      wm_log "$_dir" "two short runs fallback to plain stock own launch"
      wm_supervise_plain_stock "$_dir" "$_app"
      return $?
    fi
    wm_log "$_dir" "restarting stock with helper (short count $_count)"
    wm_show_splash "$_dir" || true
    sleep 1
  done
}
