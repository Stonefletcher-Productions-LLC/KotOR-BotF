# Join a co-op game with the host's code (or ip:port).
param([string]$Code)
. (Join-Path $PSScriptRoot "common.ps1")
$ErrorActionPreference = "Stop"
Enter-PlayerInstance
Test-Setup
if (-not $Code) { $Code = Read-Host "BoTF invite, host address or join code" }
$Code = ($Code -replace '[^A-Za-z0-9,\-\.:\[\]]', '').Trim()
$record = Get-RecordPath "join"
if ($Code) {
    Write-Host "Joining $Code ..."
    Start-Engine @("--join", $Code, "--coop-record", $record)
} else {
    Write-Host "No host address or code entered. Starting the game; use Co-op > Join a game on the main menu."
    Start-Engine @("--coop-record", $record)
}
