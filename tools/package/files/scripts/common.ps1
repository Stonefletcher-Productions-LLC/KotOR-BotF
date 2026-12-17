# Shared by the launch scripts. Everything runs from the package folder.
param([string]$RuntimeRoot = (Split-Path -Parent $PSScriptRoot))
$Root = $RuntimeRoot
$Config = Join-Path $Root "reone.cfg"
$Engine = Join-Path $Root "engine.exe"
$Logs = Join-Path $Root "logs"

function Enter-PlayerInstance {
    if (-not ('PlayerInstance' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'PlayerInstance.cs') -ErrorAction Stop
    }
    $script:PlayerInstance = [PlayerInstance]::new()
}

function Test-Setup {
    if (-not (Test-Path $Config)) {
        Write-Host "First run: setting up the game folders."
        & (Join-Path $PSScriptRoot "setup.ps1")
    }
    if (-not (Test-Path $Config)) {
        throw "Setup did not finish; run Setup.cmd."
    }
}

function Get-RecordPath([string]$Role) {
    New-Item -ItemType Directory -Force $Logs | Out-Null
    # Keep the last 20 recordings.
    Get-ChildItem $Logs -Filter "*.jsonl" | Sort-Object LastWriteTime -Descending | Select-Object -Skip 20 | Remove-Item -Force
    return Join-Path "logs" ("{0}_{1}.jsonl" -f $Role, (Get-Date -Format "yyyyMMdd_HHmmss"))
}

# The co-op layouts a host can pick, named as the in-game Co-op menu names them.
# Bonds of the Force is two-player only (issue #245): Host Three-Player
# ("story") is retired, and an older shortcut asking for it hosts Host Co-op.
$CoopModes = @{ paired = "Host Co-op" }

function Resolve-CoopMode([string]$Mode) {
    $Mode = "$Mode".Trim().ToLowerInvariant()
    if (-not $Mode -or $Mode -eq "story") { return "paired" }
    return $Mode
}

function Start-Engine([string[]]$EngineArgs, [string]$Mode = "paired") {
    # A joiner sends no mode and plays the host's: an explicit one is refused
    # by a host in the other layout. Hosting and solo play always name a
    # campaign mode, which also overrides an older saved config.
    if ($EngineArgs -notcontains "--join") {
        $Mode = Resolve-CoopMode $Mode
        if (-not $CoopModes.ContainsKey($Mode)) { throw "Unknown co-op mode '$Mode'. Use paired." }
        $EngineArgs = @("--coop-mode", $Mode) + $EngineArgs
    }
    if (-not (Test-Path -LiteralPath $Engine)) { throw "engine.exe is missing from $Root. Extract the whole package again." }
    # engine.exe is a console program. Start it without a console window, so
    # closing a stray console cannot end the game. Its log is engine.log beside
    # it, written by the engine itself. CreateNoWindow (not a hidden window
    # style) keeps the game window itself visible.
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = $Engine
    $start.WorkingDirectory = $Root
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.Arguments = ($EngineArgs | ForEach-Object {
        if ($_ -match '[\s"]' -or $_ -eq "") { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
    }) -join " "
    $script:PlayerInstance.Start($start).Dispose()
}
