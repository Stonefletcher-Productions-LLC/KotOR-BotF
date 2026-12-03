# Host a co-op game: the game starts hosting; choose New Game or Load Game.
. (Join-Path $PSScriptRoot "common.ps1")
Test-Setup
$record = Get-RecordPath "host"
Write-Host "Starting the game as host. Open Co-op to copy an invite or a configured service code."
Start-Engine @("--host", "--coop-record", $record)
