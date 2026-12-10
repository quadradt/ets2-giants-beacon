@echo off
rem Doppelklick installiert das Plugin. Fuer American Truck Simulator: install.bat ats
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
pause
