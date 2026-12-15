# WingmanQOL Step 4 capture - READ ONLY on the unit.
# Run on the PC with MPC Sample connected by USB-C, Developer Mode ON.
# Writes wingman-capture.txt next to this script. Send that file back to Muse.
$ErrorActionPreference = "Continue"
$out = Join-Path $PSScriptRoot "wingman-capture.txt"
"=== WingmanQOL capture $(Get-Date -Format o) ===" | Out-File $out -Encoding utf8

"# Host USB audio/network devices" | Out-File $out -Append -Encoding utf8
Get-PnpDevice -PresentOnly | Where-Object { $_.FriendlyName -match "MPC|Sample" } |
  Format-Table Status, Class, FriendlyName -AutoSize | Out-String |
  Out-File $out -Append -Encoding utf8
Get-NetAdapter | Format-Table Name, InterfaceDescription, Status, LinkSpeed -AutoSize |
  Out-String | Out-File $out -Append -Encoding utf8

$hosts = @("mpc-sample.local", "192.168.155.1")
$target = $null
foreach ($h in $hosts) {
  if (Test-Connection -ComputerName $h -Count 1 -Quiet) { $target = $h; break }
}
if (-not $target) {
  "UNIT NOT REACHABLE: neither mpc-sample.local nor 192.168.155.1 answered ping." |
    Out-File $out -Append -Encoding utf8
  Write-Host "Unit not reachable. Check USB-C data cable + Developer Mode ON. See $out"
  exit 1
}
"Unit host: $target" | Out-File $out -Append -Encoding utf8

# Read-only remote commands. No writes on the unit.
$remote = @'
echo "--- uname"; uname -a
echo "--- os-release"; cat /etc/os-release 2>/dev/null
echo "--- processes"; ps aux 2>/dev/null || ps
echo "--- stock app candidates"; ls -l /usr/bin/ 2>/dev/null | grep -i -E "mpc|sample|akai"
echo "--- services"; systemctl list-units --type=service --no-pager 2>/dev/null | grep -i -E "mpc|sample|akai"; ls /etc/systemd/system/ 2>/dev/null
echo "--- first4096 hashes"; for f in /usr/bin/*[Mm][Pp][Cc]* /usr/bin/*[Ss]ample*; do [ -f "$f" ] && echo "$f" && head -c 4096 "$f" | sha256sum; done
echo "--- build-id"; for f in /usr/bin/*[Mm][Pp][Cc]* /usr/bin/*[Ss]ample*; do [ -f "$f" ] && echo "$f" && (readelf -n "$f" 2>/dev/null | grep -i "build id" || echo "no readelf/build-id"); done
echo "--- usb gadget"; ls -R /sys/kernel/config/usb_gadget/ 2>/dev/null; ls /sys/class/udc/ 2>/dev/null
echo "--- network"; ip addr 2>/dev/null || ifconfig
echo "--- audio"; cat /proc/asound/cards 2>/dev/null; ls /proc/asound/ 2>/dev/null
echo "--- mounts"; mount | grep -E "sdcard|mmc|vfat|exfat"
echo "--- done"
'@
$remote | ssh -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10 "root@$target" "sh -s" |
  Out-File $out -Append -Encoding utf8

Write-Host "Done. Send this file back to Muse: $out"
