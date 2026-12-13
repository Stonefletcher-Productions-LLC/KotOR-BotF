@echo off
rem First-run setup: tell the game where your KotOR and KotOR II installs are.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0scripts\setup.ps1" %*
pause
