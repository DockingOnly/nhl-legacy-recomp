@echo off
rem Packs the latest logs and a system summary into one zip to send with a bug report.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0share-logs.ps1"
pause
