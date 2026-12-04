# Host a co-op game: the game starts hosting; choose New Game or Load Game.
#   Host.cmd paired   Host Co-op: two players, two characters each
#   Host.cmd story    Host Three-Player: up to three players, one character each
param([string]$Mode)
. (Join-Path $PSScriptRoot "common.ps1")
Test-Setup
if (-not $Mode) {
    Write-Host "1) Host Co-op: two players, each with their own character and a companion"
    Write-Host "2) Host Three-Player: the host plus up to two guests playing companions"
    $Mode = $(if ((Read-Host "Choose 1 or 2 [1]").Trim() -eq "2") { "story" } else { "paired" })
}
$Mode = $Mode.ToLowerInvariant()
if (-not $CoopModes.ContainsKey($Mode)) {
    Write-Host "Unknown mode '$Mode'. Use paired or story."
    exit 2
}
$record = Get-RecordPath "host"
Write-Host "Starting the game as host ($($CoopModes[$Mode])). Open Co-op to copy an invite or a configured service code."
Start-Engine @("--host", "--coop-record", $record) $Mode
