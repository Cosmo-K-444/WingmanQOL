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

# wm_stock_binary_hash <stock-app-path>
# Hash of the first 4096 bytes: stable identity, cheap to capture.
wm_stock_binary_hash() {
  [ -f "$1" ] || return 1
  head -c 4096 "$1" | sha256sum | awk '{print $1}'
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
# Read-only build-identity capture, run on every Yes boot before any
# mod activation, so Step 4 needs no network/developer shell.
# Writes ONLY <mod-dir>/logs/capture.txt. Reads only: date, uname,
# os-release, process list, stock app candidates in /usr/bin
# (mpc/sample/akai in the name), service listing, first-4096 sha256
# of each candidate, build-id if readelf is available, USB gadget
# config listing, ip addr, /proc/asound/cards, mounts.
# Root prefix defaults to $WINGMAN_CAPTURE_ROOT (empty on the unit);
# tests point it at a fake root. Every probe is guarded: a missing
# tool or file records "(unavailable)" and capture continues.
# Returns non-zero only if capture.txt itself cannot be written;
# the caller must continue to stock either way.
wm_capture_identity() {
  _mod=$1
  _root=${2:-${WINGMAN_CAPTURE_ROOT:-}}
  mkdir -p "$_mod/logs" 2>/dev/null || return 1
  {
    echo "=== WingmanQOL capture ==="
    echo "--- date"
    date '+%Y-%m-%dT%H:%M:%S%z' 2>/dev/null || echo "(unavailable)"
    echo "--- uname"
    uname -a 2>/dev/null || echo "(unavailable)"
    echo "--- os-release"
    cat "$_root/etc/os-release" 2>/dev/null || echo "(unavailable)"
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
      printf 'first4096-sha256 %s ' "$_f"
      head -c 4096 "$_f" 2>/dev/null | sha256sum 2>/dev/null | awk '{print $1}' \
        || echo "(unavailable)"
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
    else
      echo "(systemctl unavailable)"
    fi
    ls "$_root/etc/systemd/system" 2>/dev/null || true
    ls "$_root/lib/systemd/system" 2>/dev/null || true
    echo "--- usb gadget config"
    ls -R "$_root/sys/kernel/config/usb_gadget" 2>/dev/null \
      || echo "(unavailable)"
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
