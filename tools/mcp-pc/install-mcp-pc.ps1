<#
.SYNOPSIS
  Guided installer for the WingmanQOL MCP server on this PC.

.DESCRIPTION
  Copies companion/mcp-server into %LOCALAPPDATA%\WingmanQOL\mcp,
  writes a start script and an MCP client config example next to it,
  and checks that Node 18+ is present.

  Node detection, in order:
    1. node on PATH
    2. %LOCALAPPDATA%\WingmanQOL\node\node.exe (portable copy
       downloaded by an earlier run of this script)
    3. %LOCALAPPDATA%\Programs\node-*\node.exe (portable copies)
  The first Node 18+ found is used. If a portable copy is used,
  the start script and the config example point at that exact
  node.exe path, so no system Node is needed.

  If no Node 18+ is found, the script stops and offers a guided
  choice (typed, never silent):
    PORTABLE - download the official Node LTS portable zip from
               nodejs.org over HTTPS into
               %LOCALAPPDATA%\WingmanQOL\node and use it. The
               exact version and URL are shown first and a second
               typed DOWNLOAD confirmation is required before
               anything is downloaded. The zip is verified against
               the official SHASUMS256.txt before it is unpacked.
               No PATH, registry or system change is made.
    BROWSER  - open the official Node download page and stop with
               instructions; install Node yourself, then re-run.
    ABORT    - stop; nothing is downloaded or written.

  This is a guided, user-run script. It is NOT a silent install:
  it prints exactly what it will do and asks before writing or
  downloading. It does not:
    - download or install anything without the typed
      confirmations above (and -Yes never authorizes a download)
    - edit any MCP client config
    - touch PATH, the registry, startup items, scheduled tasks
      or firewall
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
  Default: https://192.168.155.1:7443 (the USB-network fallback IP).
  0.3.35: the unit binds HTTPS only (HTTP 7411 removed); a plain
  http:// URL is refused. The unit certificate is self-signed, so
  the generated start script sets NODE_TLS_REJECT_UNAUTHORIZED=0
  (test-only handling; affects only that process).
  wingman.local can be used here only once mDNS is proven on the
  unit; until then the IP is the reliable address.

.PARAMETER Mock
  Write the start script and config example in mock mode
  (MOCK=1, no unit needed) instead of unit mode.

.PARAMETER Yes
  Skip the typed INSTALL confirmation. The script still prints
  every action. -Yes does NOT authorize downloading Node: if no
  Node 18+ is found, the script stops and asks you to re-run
  without -Yes so you can make the guided Node choice yourself.
  Without -Yes it asks first; that is the default.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install-mcp-pc.ps1 -WhatIf

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install-mcp-pc.ps1
#>
[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'Medium')]
param(
    [string]$SourcePath,
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'WingmanQOL\mcp'),
    [string]$UnitUrl = 'https://192.168.155.1:7443',
    [switch]$Mock,
    [switch]$Yes
)

$ErrorActionPreference = 'Stop'

# 0.3.35: the unit binds HTTPS only; HTTP 7411 removed completely.
if (-not $Mock -and $UnitUrl -notmatch '^https://') {
    Write-Error "UnitUrl must start with https:// (0.3.35 removed HTTP 7411; the unit binds HTTPS only), got: $UnitUrl"
}

function Write-Step([string]$Message) {
    Write-Host ''
    Write-Host "== $Message"
}

# Run a candidate node.exe and report its version, or $null if it
# cannot be run or its version cannot be parsed.
function Get-NodeInfo([string]$ExePath) {
    $text = $null
    try {
        $text = (& $ExePath --version 2>$null | Select-Object -First 1)
    } catch {
        return $null
    }
    if (-not $text) { return $null }
    $text = ([string]$text).Trim()
    if ($text -match '^v(\d+)\.(\d+)\.(\d+)') {
        $major = [int]$Matches[1]
    } else {
        return $null
    }
    return [pscustomobject]@{
        Path        = $ExePath
        VersionText = $text
        Major       = $major
    }
}

# --- 1. Detect Node 18+; offer a guided install if missing -----------
$portableNodeDir = Join-Path $env:LOCALAPPDATA 'WingmanQOL\node'
$portableNodeExe = Join-Path $portableNodeDir 'node.exe'

Write-Step 'Checking Node.js (18 or newer required)'

$candidates = @()

$pathNode = Get-Command node -ErrorAction SilentlyContinue
if ($pathNode -and $pathNode.Source) {
    $candidates += [pscustomobject]@{
        Path = $pathNode.Source; Source = 'PATH'; IsPortable = $false
    }
} elseif ($pathNode) {
    # Alias/function with no file path: probe it by name.
    $candidates += [pscustomobject]@{
        Path = 'node'; Source = 'PATH'; IsPortable = $false
    }
}

if (Test-Path -LiteralPath $portableNodeExe -PathType Leaf) {
    $candidates += [pscustomobject]@{
        Path = $portableNodeExe
        Source = 'WingmanQOL portable copy'
        IsPortable = $true
    }
}

$programsDir = Join-Path $env:LOCALAPPDATA 'Programs'
$programNodes = @()
if (Test-Path -LiteralPath $programsDir -PathType Container) {
    $folders = Get-ChildItem -LiteralPath $programsDir -Directory `
        -Filter 'node-*' -ErrorAction SilentlyContinue
    foreach ($folder in $folders) {
        $exe = Join-Path $folder.FullName 'node.exe'
        if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { continue }
        $sortVersion = [version]'0.0.0'
        if ($folder.Name -match '^node-v(\d+\.\d+\.\d+)') {
            $sortVersion = [version]$Matches[1]
        }
        $programNodes += [pscustomobject]@{
            Path = $exe
            Source = 'portable copy under Programs'
            IsPortable = $true
            SortVersion = $sortVersion
        }
    }
}
$candidates += @($programNodes | Sort-Object SortVersion -Descending)

$selectedNode = $null
foreach ($candidate in $candidates) {
    $info = Get-NodeInfo $candidate.Path
    if (-not $info) {
        Write-Host "Found $($candidate.Path) ($($candidate.Source)) but could not run it or parse its version."
        continue
    }
    Write-Host "Found node $($info.VersionText) at $($info.Path) ($($candidate.Source))"
    if ($info.Major -ge 18 -and -not $selectedNode) {
        $selectedNode = [pscustomobject]@{
            Path        = $info.Path
            VersionText = $info.VersionText
            Major       = $info.Major
            Source      = $candidate.Source
            IsPortable  = $candidate.IsPortable
        }
    }
}

$nodeDownloaded = $false
$nodePlannedDownload = $false

if (-not $selectedNode) {
    Write-Host ''
    Write-Host 'No Node.js 18 or newer was found on PATH, in'
    Write-Host "$portableNodeDir, or under $programsDir\node-*."
    Write-Host 'The MCP server needs Node 18+. Nothing has been'
    Write-Host 'downloaded or written yet.'

    if ($WhatIfPreference) {
        # Preview only: show the plan with the portable path the
        # real run would use. -WhatIf never prompts or downloads.
        Write-Host ''
        Write-Host 'WhatIf: a real run would stop here and offer a'
        Write-Host 'guided choice (PORTABLE download from nodejs.org,'
        Write-Host 'BROWSER download page, or ABORT). The plan below'
        Write-Host "assumes the PORTABLE choice into $portableNodeDir."
        $nodePlannedDownload = $true
        $selectedNode = [pscustomobject]@{
            Path        = $portableNodeExe
            VersionText = '(latest LTS, to be downloaded)'
            Major       = 0
            Source      = 'guided portable download (planned)'
            IsPortable  = $true
        }
    } elseif ($Yes) {
        # -Yes skips the INSTALL confirmation only. It must never
        # turn into a silent Node download.
        Write-Host ''
        Write-Host '-Yes does not authorize downloading Node, and this'
        Write-Host 'script never installs anything silently.'
        Write-Host 'Re-run without -Yes to make the guided Node choice:'
        Write-Host '  PORTABLE - download the official Node LTS portable'
        Write-Host "             zip into $portableNodeDir"
        Write-Host '  BROWSER  - open https://nodejs.org/en/download'
        Write-Host '             and install Node yourself'
        Write-Host '  ABORT    - stop'
        exit 1
    } else {
        Write-Host ''
        Write-Host 'Choose how to get Node (guided, not silent):'
        Write-Host '  PORTABLE - download the official Node LTS portable'
        Write-Host '             zip from nodejs.org (HTTPS, SHA256-'
        Write-Host "             verified) into $portableNodeDir"
        Write-Host '             and use it. No PATH or registry change;'
        Write-Host '             the MCP config will point at that'
        Write-Host '             node.exe. Exact version and URL are'
        Write-Host '             shown before anything downloads.'
        Write-Host '  BROWSER  - open the official download page'
        Write-Host '             https://nodejs.org/en/download and stop;'
        Write-Host '             install Node 18+ yourself, open a new'
        Write-Host '             PowerShell window, then re-run this script.'
        Write-Host '  ABORT    - stop. Nothing is downloaded or written.'
        $choice = Read-Host 'Type PORTABLE, BROWSER or ABORT'

        if ($choice -eq 'BROWSER') {
            Write-Host 'Opening https://nodejs.org/en/download ...'
            Start-Process 'https://nodejs.org/en/download'
            Write-Host 'Install the Node LTS release (18 or newer) yourself,'
            Write-Host 'open a new PowerShell window, then run this script'
            Write-Host 'again. Nothing was downloaded or written by this script.'
            exit 1
        }
        if ($choice -ne 'PORTABLE') {
            Write-Host 'Stopped. Nothing was downloaded or written.'
            exit 0
        }

        # PORTABLE: resolve the current official LTS release first,
        # show the exact URL, and ask again before downloading.
        $arch = $env:PROCESSOR_ARCHITEW6432
        if (-not $arch) { $arch = $env:PROCESSOR_ARCHITECTURE }
        $nodeArch = $null
        if ($arch -eq 'AMD64') { $nodeArch = 'x64' }
        if ($arch -eq 'ARM64') { $nodeArch = 'arm64' }
        if (-not $nodeArch) {
            Write-Host "No official portable Node zip is offered for architecture '$arch'."
            Write-Host 'Install Node 18+ yourself from https://nodejs.org/en/download ,'
            Write-Host 'open a new PowerShell window, then run this script again.'
            exit 1
        }

        # Windows PowerShell 5.1 may default to older TLS; nodejs.org
        # requires TLS 1.2 or newer.
        [System.Net.ServicePointManager]::SecurityProtocol = `
            [System.Net.ServicePointManager]::SecurityProtocol -bor `
            [System.Net.SecurityProtocolType]::Tls12
        $ProgressPreference = 'SilentlyContinue'

        $indexUrl = 'https://nodejs.org/dist/index.json'
        Write-Host ''
        Write-Host "Looking up the current Node LTS release at $indexUrl"
        Write-Host '(release metadata only; nothing is downloaded yet).'
        $ltsEntry = $null
        try {
            $index = (Invoke-WebRequest -Uri $indexUrl -UseBasicParsing `
                -TimeoutSec 60).Content | ConvertFrom-Json
            foreach ($entry in $index) {
                if ($entry.lts -and ($entry.files -contains "win-$nodeArch-zip")) {
                    $ltsEntry = $entry
                    break
                }
            }
        } catch {
            Write-Host "Could not read $indexUrl : $($_.Exception.Message)"
            Write-Host 'Check the network connection, or re-run and choose'
            Write-Host 'BROWSER to install Node yourself. Nothing was downloaded.'
            exit 1
        }
        if (-not $ltsEntry) {
            Write-Host 'No Node LTS portable zip was listed for this PC.'
            Write-Host 'Re-run and choose BROWSER to install Node yourself.'
            exit 1
        }

        $nodeVersion = [string]$ltsEntry.version
        $zipName = "node-$nodeVersion-win-$nodeArch.zip"
        $zipUrl = "https://nodejs.org/dist/$nodeVersion/$zipName"
        $shasumsUrl = "https://nodejs.org/dist/$nodeVersion/SHASUMS256.txt"

        Write-Step 'Portable Node download (nothing downloaded yet)'
        Write-Host "Version:     Node $nodeVersion LTS ($($ltsEntry.lts))"
        Write-Host "Download:    $zipUrl"
        Write-Host "Checksum:    $shasumsUrl"
        Write-Host "Destination: $portableNodeDir"
        if (Test-Path -LiteralPath $portableNodeDir) {
            Write-Host '             That folder already exists and its'
            Write-Host '             contents will be replaced (only after'
            Write-Host '             the download passes SHA256 verification).'
        }
        Write-Host 'The zip is downloaded over HTTPS and verified against'
        Write-Host 'the official SHA256 checksum before it is unpacked.'
        Write-Host 'No PATH, registry, startup or firewall change is made.'
        Write-Host 'The portable copy stays in place even if you decline'
        Write-Host 'the MCP INSTALL step afterwards; delete the folder'
        Write-Host 'above to remove it.'
        $confirm = Read-Host 'Type DOWNLOAD to download it, anything else to stop'
        if ($confirm -ne 'DOWNLOAD') {
            Write-Host 'Stopped. Nothing was downloaded or written.'
            exit 0
        }

        $stagingDir = Join-Path $env:TEMP `
            ('wingmanqol-node-' + [guid]::NewGuid().ToString('N'))
        $downloadError = $null
        try {
            New-Item -ItemType Directory -Path $stagingDir -Force | Out-Null
            $zipPath = Join-Path $stagingDir $zipName
            $shasumsPath = Join-Path $stagingDir 'SHASUMS256.txt'

            Write-Host "Downloading $zipUrl ..."
            Invoke-WebRequest -Uri $zipUrl -UseBasicParsing `
                -TimeoutSec 300 -OutFile $zipPath
            Write-Host "Downloading $shasumsUrl ..."
            Invoke-WebRequest -Uri $shasumsUrl -UseBasicParsing `
                -TimeoutSec 60 -OutFile $shasumsPath

            $expectedHash = $null
            foreach ($line in (Get-Content -LiteralPath $shasumsPath)) {
                $parts = $line -split '\s+'
                if ($parts.Count -ge 2 -and $parts[1].TrimStart('*') -eq $zipName) {
                    $expectedHash = $parts[0].ToLowerInvariant()
                    break
                }
            }
            if (-not $expectedHash) {
                throw "No SHA256 entry for $zipName in SHASUMS256.txt."
            }
            $actualHash = (Get-FileHash -LiteralPath $zipPath `
                -Algorithm SHA256).Hash.ToLowerInvariant()
            if ($actualHash -ne $expectedHash) {
                throw 'SHA256 mismatch for the downloaded zip; refusing to unpack it.'
            }
            Write-Host 'SHA256 verified against the official checksum.'

            $extractDir = Join-Path $stagingDir 'extract'
            Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force
            $extractRoot = $null
            if (Test-Path -LiteralPath (Join-Path $extractDir 'node.exe') -PathType Leaf) {
                $extractRoot = $extractDir
            } else {
                foreach ($folder in (Get-ChildItem -LiteralPath $extractDir -Directory)) {
                    if (Test-Path -LiteralPath (Join-Path $folder.FullName 'node.exe') -PathType Leaf) {
                        $extractRoot = $folder.FullName
                        break
                    }
                }
            }
            if (-not $extractRoot) {
                throw 'node.exe was not found inside the downloaded zip.'
            }

            # Verified download in hand: now replace the portable
            # folder. The path is fixed by construction above
            # (%LOCALAPPDATA%\WingmanQOL\node); nothing else is removed.
            if (Test-Path -LiteralPath $portableNodeDir) {
                Remove-Item -LiteralPath $portableNodeDir -Recurse -Force
            }
            New-Item -ItemType Directory -Path $portableNodeDir -Force | Out-Null
            Copy-Item -Path (Join-Path $extractRoot '*') `
                -Destination $portableNodeDir -Recurse -Force
            Write-Host "Portable Node unpacked into $portableNodeDir"
        } catch {
            $downloadError = $_.Exception.Message
        } finally {
            if (Test-Path -LiteralPath $stagingDir) {
                Remove-Item -LiteralPath $stagingDir -Recurse -Force `
                    -ErrorAction SilentlyContinue
            }
        }
        if ($downloadError) {
            Write-Host "Portable Node download failed: $downloadError"
            Write-Host 'Re-run and choose BROWSER to install Node yourself,'
            Write-Host 'or try PORTABLE again. The MCP server was not installed.'
            exit 1
        }

        $downloadedInfo = Get-NodeInfo $portableNodeExe
        if (-not $downloadedInfo -or $downloadedInfo.Major -lt 18) {
            Write-Host "Downloaded Node at $portableNodeExe did not report version 18+."
            Write-Host 'Delete that folder, then re-run and choose BROWSER'
            Write-Host 'to install Node yourself. The MCP server was not installed.'
            exit 1
        }
        Write-Host "Using node $($downloadedInfo.VersionText) at $($downloadedInfo.Path)"
        $nodeDownloaded = $true
        $selectedNode = [pscustomobject]@{
            Path        = $downloadedInfo.Path
            VersionText = $downloadedInfo.VersionText
            Major       = $downloadedInfo.Major
            Source      = 'guided portable download'
            IsPortable  = $true
        }
    }
}

# What the start script and config example will call. A portable
# copy is referenced by its full node.exe path so the MCP server
# works with no system Node on PATH.
if ($selectedNode.IsPortable) {
    $nodeCommand = $selectedNode.Path
} else {
    $nodeCommand = 'node'
}

# --- 2. Locate and validate the source files -------------------------
if (-not $SourcePath) {
    $SourcePath = Join-Path $PSScriptRoot '..\..\companion\mcp-server'
}
$SourcePath = [System.IO.Path]::GetFullPath($SourcePath)
$filesToCopy = @('index.mjs', 'test.mjs', 'package.json', 'README.md')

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
if ($nodeDownloaded) {
    Write-Step 'Plan (MCP files not written yet; portable Node already downloaded above)'
} else {
    Write-Step 'Plan (nothing has been written yet)'
}
if ($nodePlannedDownload) {
    Write-Host '0. Real run only: guided Node choice first (PORTABLE'
    Write-Host '   download needs its own typed DOWNLOAD confirmation;'
    Write-Host "   -WhatIf downloads nothing). Assumed destination:"
    Write-Host "   $portableNodeDir"
}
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
Write-Host "   Node: $($selectedNode.VersionText) via $nodeCommand ($($selectedNode.Source))"
if ($selectedNode.IsPortable) {
    Write-Host '   The start script and config example will reference'
    Write-Host '   that node.exe path directly (no system Node needed).'
}
Write-Host '5. Verify the copies by SHA256 against the source.'
Write-Host ''
Write-Host 'Not done by this script: editing any MCP client config,'
Write-Host 'PATH/registry/startup/task/firewall changes, starting the'
Write-Host 'server, contacting the unit. You wire the client config'
Write-Host 'up yourself from the example file (see README.md in this folder).'

if ($WhatIfPreference) {
    Write-Host ''
    Write-Host 'WhatIf: stopping here. Nothing was written or downloaded.'
    exit 0
}
if (-not $Yes) {
    $answer = Read-Host 'Type INSTALL to continue, anything else to stop'
    if ($answer -ne 'INSTALL') {
        Write-Host 'Stopped. Nothing was written.'
        if ($nodeDownloaded) {
            Write-Host "The portable Node copy remains at $portableNodeDir ;"
            Write-Host 'delete that folder to remove it.'
        }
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
    # NODE_TLS_REJECT_UNAUTHORIZED=0: the unit cert is self-signed
    # (test-only handling; only this process is affected).
    $envLines = "`$env:UNIT_URL = '$UnitUrl'`n`$env:NODE_TLS_REJECT_UNAUTHORIZED = '0'"
}
if ($selectedNode.IsPortable) {
    $escapedNodePath = $selectedNode.Path -replace "'", "''"
    $nodeLine = "`$nodeExe = '$escapedNodePath'"
    $nodeCall = '$nodeExe'
} else {
    $nodeLine = '# Node from PATH (system install).'
    $nodeCall = 'node'
}
$startScript = @"
# WingmanQOL MCP server start script (generated by install-mcp-pc.ps1).
# Stdio mode by default: an MCP client normally spawns this.
# Manual HTTP mode:  .\start-mcp.ps1 -Http
#   then point the client at http://127.0.0.1:47822/mcp
param([switch]`$Http)
`$ErrorActionPreference = 'Stop'
$envLines
$nodeLine
`$server = Join-Path `$PSScriptRoot 'index.mjs'
if (`$Http) {
    & $nodeCall `$server --http
} else {
    & $nodeCall `$server
}
"@
$startPath = Join-Path $InstallRoot 'start-mcp.ps1'
if ($PSCmdlet.ShouldProcess($startPath, 'Write start script')) {
    # UTF-8 (with BOM under Windows PowerShell 5.1) so a portable
    # node.exe path containing non-ASCII characters survives.
    Set-Content -LiteralPath $startPath -Value $startScript -Encoding UTF8
    Write-Host "  wrote $startPath"
}

# --- 6. MCP client config example --------------------------------------
$indexPath = Join-Path $InstallRoot 'index.mjs'
$envBlock = $null
if ($Mock) {
    $envBlock = [ordered]@{ MOCK = '1' }
} else {
    $envBlock = [ordered]@{ UNIT_URL = $UnitUrl
                            NODE_TLS_REJECT_UNAUTHORIZED = '0' }
}
$configExample = [ordered]@{
    mcpServers = [ordered]@{
        'wingman-qol' = [ordered]@{
            command = $nodeCommand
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
Write-Host "Node: $($selectedNode.VersionText) via $nodeCommand ($($selectedNode.Source))"
Write-Host ''
Write-Host 'Next steps (yours to do, nothing was wired up for you):'
Write-Host "1. Open $configPath"
Write-Host '2. Merge the wingman-qol entry into your MCP client config.'
if ($selectedNode.IsPortable) {
    Write-Host '   Its command is the full portable node.exe path, so it'
    Write-Host '   works without a system Node install.'
}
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
if ($selectedNode.IsPortable -and $selectedNode.Path -eq $portableNodeExe) {
    Write-Host "The uninstaller leaves the portable Node copy at"
    Write-Host "$portableNodeDir ; delete that folder yourself if you"
    Write-Host 'no longer want it.'
}
