# Host a co-op game: the game starts hosting; choose New Game or Load Game.
. (Join-Path $PSScriptRoot "common.ps1")
Test-Setup
$record = Get-RecordPath "host"
Write-Host "Starting the game as host. On LAN, share your IP address and UDP port 27015. If a co-op service is configured, you can also share the code shown in the Co-op screen."
Start-Engine @("--host", "--coop-record", $record)
