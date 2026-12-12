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
