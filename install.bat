@echo off
rem Installer di Studify per Windows: doppio clic. Dice cosa installerebbe e chiede conferma prima di farlo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1"
pause
