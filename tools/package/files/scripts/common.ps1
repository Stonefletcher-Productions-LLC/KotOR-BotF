# Shared by the launch scripts. Everything runs from the package folder.
$Root = Split-Path -Parent $PSScriptRoot
$Config = Join-Path $Root "reone.cfg"
$Engine = Join-Path $Root "engine.exe"
$Logs = Join-Path $Root "logs"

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
$CoopModes = @{ paired = "Host Co-op"; story = "Host Three-Player" }

function Start-Engine([string[]]$EngineArgs, [string]$Mode = "story") {
    # A joiner sends no mode and plays the host's: an explicit one is refused
    # by a host in the other layout. Hosting and solo play always name a
    # campaign mode, which also overrides an older saved config.
    if ($EngineArgs -notcontains "--join") {
        if (-not $CoopModes.ContainsKey($Mode)) { throw "Unknown co-op mode '$Mode'. Use paired or story." }
        $EngineArgs = @("--coop-mode", $Mode) + $EngineArgs
    }
    Start-Process -FilePath $Engine -ArgumentList $EngineArgs -WorkingDirectory $Root
}
