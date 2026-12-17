# Host a co-op game: the game starts hosting; choose New Game or Load Game.
#   Host.cmd          Host Co-op: two players, two characters each
#   Host.cmd paired   the same
# Host Three-Player is retired (issue #245); "Host.cmd story" hosts Host Co-op.
param([string]$Mode)
. (Join-Path $PSScriptRoot "common.ps1")
$ErrorActionPreference = "Stop"
Enter-PlayerInstance
Test-Setup
$Mode = Resolve-CoopMode $Mode
if (-not $CoopModes.ContainsKey($Mode)) {
    Write-Host "Unknown mode '$Mode'. Use paired."
    exit 2
}
$record = Get-RecordPath "host"
Write-Host "Starting the game as host ($($CoopModes[$Mode])). Open Co-op to copy an invite or a configured service code."
Start-Engine @("--host", "--coop-record", $record) $Mode
