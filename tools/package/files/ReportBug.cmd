@echo off
rem Pack your logs and settings (no game files) into a zip to send to the developer.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0scripts\report.ps1" %*
pause
