<#
.SYNOPSIS
  Guided uninstaller for the WingmanQOL MCP server copy on this PC.

.DESCRIPTION
  Removes %LOCALAPPDATA%\WingmanQOL\mcp (the folder written by
  install-mcp-pc.ps1) after showing what is in it and asking.

  It does not:
    - edit any MCP client config (remove the wingman-qol entry
      yourself; the script reminds you at the end)
    - uninstall Node
    - touch the repo copy, the card, or the unit

.PARAMETER InstallRoot
  Folder to remove. Default: %LOCALAPPDATA%\WingmanQOL\mcp
  Safety: the path must end in WingmanQOL\mcp and live under
  %LOCALAPPDATA%, or the script refuses.

.PARAMETER Yes
  Skip the typed confirmation. The script still prints every
  action. Without -Yes it asks first; that is the default.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\uninstall-mcp-pc.ps1 -WhatIf

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\uninstall-mcp-pc.ps1
#>
[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'WingmanQOL\mcp'),
    [switch]$Yes
)

$ErrorActionPreference = 'Stop'

$full = [System.IO.Path]::GetFullPath($InstallRoot)
$localAppData = [System.IO.Path]::GetFullPath($env:LOCALAPPDATA)
$expectedTail = Join-Path 'WingmanQOL' 'mcp'

# Refuse anything that is not exactly the install folder shape.
if (-not $full.StartsWith($localAppData, [System.StringComparison]::OrdinalIgnoreCase) -or
    -not $full.EndsWith($expectedTail, [System.StringComparison]::OrdinalIgnoreCase)) {
    Write-Host "Refusing: $full"
    Write-Host "Only a path under %LOCALAPPDATA% ending in WingmanQOL\mcp"
    Write-Host 'can be removed by this script.'
    exit 1
}

if (-not (Test-Path -LiteralPath $full -PathType Container)) {
    Write-Host "Nothing to remove: $full does not exist."
    exit 0
}

Write-Host "Folder to remove: $full"
Write-Host 'Contents:'
Get-ChildItem -LiteralPath $full -Recurse -File | ForEach-Object {
    Write-Host "  $($_.FullName.Substring($full.Length + 1))  ($($_.Length) bytes)"
}
Write-Host ''
Write-Host 'Node, the repo copy and your MCP client config are not touched.'

if ($WhatIfPreference) {
    Write-Host ''
    Write-Host 'WhatIf: stopping here. Nothing was removed.'
    exit 0
}
if (-not $Yes) {
    $answer = Read-Host 'Type REMOVE to delete this folder, anything else to stop'
    if ($answer -ne 'REMOVE') {
        Write-Host 'Stopped. Nothing was removed.'
        exit 0
    }
}

if ($PSCmdlet.ShouldProcess($full, 'Remove WingmanQOL MCP install folder')) {
    Remove-Item -LiteralPath $full -Recurse -Force
    Write-Host "Removed: $full"
}

# Remove the parent WingmanQOL folder too, but only if now empty.
$parent = Split-Path -Parent $full
if ((Test-Path -LiteralPath $parent -PathType Container) -and
    -not (Get-ChildItem -LiteralPath $parent -Force)) {
    if ($PSCmdlet.ShouldProcess($parent, 'Remove now-empty WingmanQOL folder')) {
        Remove-Item -LiteralPath $parent -Force
        Write-Host "Removed empty parent: $parent"
    }
}

Write-Host ''
Write-Host 'Last step is yours: delete the wingman-qol entry from your'
Write-Host 'MCP client config, then restart the client.'
