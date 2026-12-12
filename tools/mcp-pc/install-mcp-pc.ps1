<#
.SYNOPSIS
  Guided installer for the WingmanQOL MCP server on this PC.

.DESCRIPTION
  Copies companion/mcp-server into %LOCALAPPDATA%\WingmanQOL\mcp,
  writes a start script and an MCP client config example next to it,
  and checks that Node 18+ is present.

  This is a guided, user-run script. It is NOT a silent install:
  it prints exactly what it will do and asks before writing.
  It does not:
    - download or install Node (or anything else)
    - edit any MCP client config
    - touch the registry, startup items, scheduled tasks or firewall
    - start the MCP server
    - contact the MPC Sample unit

  Prepared on the VM only. Run it on the PC only after the
  go-ahead for the permanent MCP-on-PC install.

.PARAMETER SourcePath
  Folder holding the mcp-server files. Default: the repo copy at
  ..\..\companion\mcp-server relative to this script.

.PARAMETER InstallRoot
  Destination folder. Default: %LOCALAPPDATA%\WingmanQOL\mcp

.PARAMETER UnitUrl
  Unit base URL written into the start script and config example.
  Default: http://192.168.155.1:7411 (the USB-network fallback IP).
  wingman.local can be used here only once mDNS is proven on the
  unit; until then the IP is the reliable address.

.PARAMETER Mock
  Write the start script and config example in mock mode
  (MOCK=1, no unit needed) instead of unit mode.

.PARAMETER Yes
  Skip the typed confirmation. The script still prints every
  action. Without -Yes it asks first; that is the default.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install-mcp-pc.ps1 -WhatIf

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install-mcp-pc.ps1
#>
[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'Medium')]
param(
    [string]$SourcePath,
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'WingmanQOL\mcp'),
    [string]$UnitUrl = 'http://192.168.155.1:7411',
    [switch]$Mock,
    [switch]$Yes
)

$ErrorActionPreference = 'Stop'

function Write-Step([string]$Message) {
    Write-Host ''
    Write-Host "== $Message"
}

# --- 1. Check Node first; never install it ---------------------------
Write-Step 'Checking Node.js (18 or newer required)'
$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) {
    Write-Host 'Node.js was not found on PATH.'
    Write-Host 'Install Node 18+ yourself from https://nodejs.org/ ,'
    Write-Host 'open a new PowerShell window, then run this script again.'
    Write-Host 'This script never downloads or installs Node.'
    exit 1
}
$nodeVersionText = (& node --version).Trim()
if ($nodeVersionText -notmatch '^v(\d+)\.') {
    Write-Host "Could not parse Node version: $nodeVersionText"
    exit 1
}
$nodeMajor = [int]$Matches[1]
Write-Host "Found node $nodeVersionText at $($node.Source)"
if ($nodeMajor -lt 18) {
    Write-Host 'Node 18 or newer is required. Update Node yourself, then re-run.'
    exit 1
}

# --- 2. Locate and validate the source files -------------------------
if (-not $SourcePath) {
    $SourcePath = Join-Path $PSScriptRoot '..\..\companion\mcp-server'
}
$SourcePath = [System.IO.Path]::GetFullPath($SourcePath)
$filesToCopy = @('index.mjs', 'mock-state.mjs', 'test.mjs', 'package.json', 'README.md')

Write-Step 'Checking source files'
Write-Host "Source:      $SourcePath"
Write-Host "Destination: $InstallRoot"
foreach ($name in $filesToCopy) {
    $candidate = Join-Path $SourcePath $name
    if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
        Write-Host "Missing source file: $candidate"
        Write-Host 'Run this script from the wingman-qol repo, or pass -SourcePath.'
        exit 1
    }
    Write-Host "  found $name"
}

# --- 3. Say exactly what will happen, then ask -----------------------
$mode = 'unit'
if ($Mock) { $mode = 'mock' }
Write-Step 'Plan (nothing has been written yet)'
Write-Host "1. Create folder: $InstallRoot"
Write-Host "2. Copy these files into it: $($filesToCopy -join ', ')"
if (Test-Path -LiteralPath $InstallRoot) {
    Write-Host '   The folder already exists. Existing copies of those'
    Write-Host '   files will be overwritten; other files stay untouched.'
}
Write-Host "3. Write start script:  $(Join-Path $InstallRoot 'start-mcp.ps1')"
Write-Host "4. Write config example: $(Join-Path $InstallRoot 'mcp-client-config.example.json')"
Write-Host "   Mode: $mode"
if (-not $Mock) { Write-Host "   Unit URL: $UnitUrl" }
Write-Host '5. Verify the copies by SHA256 against the source.'
Write-Host ''
Write-Host 'Not done by this script: editing any MCP client config,'
Write-Host 'registry/startup/task/firewall changes, starting the server,'
Write-Host 'contacting the unit. You wire the client config up yourself'
Write-Host 'from the example file (see README.md in this folder).'

if ($WhatIfPreference) {
    Write-Host ''
    Write-Host 'WhatIf: stopping here. Nothing was written.'
    exit 0
}
if (-not $Yes) {
    $answer = Read-Host 'Type INSTALL to continue, anything else to stop'
    if ($answer -ne 'INSTALL') {
        Write-Host 'Stopped. Nothing was written.'
        exit 0
    }
}

# --- 4. Copy ----------------------------------------------------------
Write-Step 'Installing'
if ($PSCmdlet.ShouldProcess($InstallRoot, 'Create folder and copy MCP server files')) {
    New-Item -ItemType Directory -Path $InstallRoot -Force | Out-Null
    foreach ($name in $filesToCopy) {
        Copy-Item -LiteralPath (Join-Path $SourcePath $name) `
                  -Destination (Join-Path $InstallRoot $name) -Force
        Write-Host "  copied $name"
    }
}

# --- 5. Start script ---------------------------------------------------
# Stdio by default (what an MCP client spawns); -Http for manual runs.
$envLines = ''
if ($Mock) {
    $envLines = '$env:MOCK = ''1'''
} else {
    $envLines = "`$env:UNIT_URL = '$UnitUrl'"
}
$startScript = @"
# WingmanQOL MCP server start script (generated by install-mcp-pc.ps1).
# Stdio mode by default: an MCP client normally spawns this.
# Manual HTTP mode:  .\start-mcp.ps1 -Http
#   then point the client at http://127.0.0.1:47822/mcp
param([switch]`$Http)
`$ErrorActionPreference = 'Stop'
$envLines
`$server = Join-Path `$PSScriptRoot 'index.mjs'
if (`$Http) {
    & node `$server --http
} else {
    & node `$server
}
"@
$startPath = Join-Path $InstallRoot 'start-mcp.ps1'
if ($PSCmdlet.ShouldProcess($startPath, 'Write start script')) {
    Set-Content -LiteralPath $startPath -Value $startScript -Encoding ASCII
    Write-Host "  wrote $startPath"
}

# --- 6. MCP client config example --------------------------------------
$indexPath = Join-Path $InstallRoot 'index.mjs'
$envBlock = $null
if ($Mock) {
    $envBlock = [ordered]@{ MOCK = '1' }
} else {
    $envBlock = [ordered]@{ UNIT_URL = $UnitUrl }
}
$configExample = [ordered]@{
    mcpServers = [ordered]@{
        'wingman-qol' = [ordered]@{
            command = 'node'
            args    = @($indexPath)
            env     = $envBlock
        }
    }
}
$configPath = Join-Path $InstallRoot 'mcp-client-config.example.json'
if ($PSCmdlet.ShouldProcess($configPath, 'Write MCP client config example')) {
    $json = $configExample | ConvertTo-Json -Depth 6
    # UTF-8 without BOM: the installed path may contain non-ASCII.
    [System.IO.File]::WriteAllText($configPath, $json,
        (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "  wrote $configPath"
}

# --- 7. Verify copies ---------------------------------------------------
Write-Step 'Verifying copies (SHA256)'
$allOk = $true
foreach ($name in $filesToCopy) {
    $srcHash = (Get-FileHash -LiteralPath (Join-Path $SourcePath $name) -Algorithm SHA256).Hash
    $dstHash = (Get-FileHash -LiteralPath (Join-Path $InstallRoot $name) -Algorithm SHA256).Hash
    if ($srcHash -eq $dstHash) {
        Write-Host "  OK   $name"
    } else {
        Write-Host "  FAIL $name (hash mismatch)"
        $allOk = $false
    }
}
if (-not $allOk) {
    Write-Host 'Verification failed. Re-run the installer; do not use this copy yet.'
    exit 1
}

Write-Step 'Done'
Write-Host "Installed to: $InstallRoot"
Write-Host ''
Write-Host 'Next steps (yours to do, nothing was wired up for you):'
Write-Host "1. Open $configPath"
Write-Host '2. Merge the wingman-qol entry into your MCP client config.'
Write-Host '3. Restart the MCP client and check the wingman-qol tools appear.'
if ($Mock) {
    Write-Host '4. Mock mode: tools answer from in-memory state, no unit needed.'
} else {
    Write-Host '4. Unit mode: connect the unit by USB and boot it with Yes'
    Write-Host "   first; the server proxies $UnitUrl"
}
Write-Host ''
Write-Host 'To remove it later: .\uninstall-mcp-pc.ps1 (in the repo folder),'
Write-Host 'then delete the wingman-qol entry from your client config.'
