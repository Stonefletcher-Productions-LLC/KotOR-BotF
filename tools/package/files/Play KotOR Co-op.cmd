@echo off
rem One click: finds your games the first time, then Host / Join / Play solo.
start "" "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -WindowStyle Hidden -File "%~dp0scripts\launcher.ps1"
