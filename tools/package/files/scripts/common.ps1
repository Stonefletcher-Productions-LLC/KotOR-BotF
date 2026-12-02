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

function Start-Engine([string[]]$EngineArgs) {
    # Campaign co-op is the supported player mode, including older saved configs.
    $EngineArgs = @("--coop-mode", "story") + $EngineArgs
    Start-Process -FilePath $Engine -ArgumentList $EngineArgs -WorkingDirectory $Root
}
