@echo off
rem Doble clic para jugar a Payback 3 UP en Windows.
rem Argumentos opcionales: -Segundos 60, -Traza, -LimpiarCache (se pasan a scripts\jugar_windows.ps1).
title Payback 3 UP
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\jugar_windows.ps1" %*
if "%~1"=="" pause
