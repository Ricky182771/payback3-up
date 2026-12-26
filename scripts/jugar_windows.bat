@echo off
rem Lanzador rapido de Payback 3 UP en Windows: doble clic o "jugar_windows.bat -Segundos 60".
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0jugar_windows.ps1" %*
if errorlevel 1 pause
