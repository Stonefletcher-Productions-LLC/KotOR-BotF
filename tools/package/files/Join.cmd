@echo off
rem Join a co-op game with the code your host gave you.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0scripts\join.ps1" %*
rem Keep an error on screen instead of closing the window.
if errorlevel 1 pause
