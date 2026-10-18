@echo off
rem Aggiorna Studify per Windows: doppio clic. Dice cosa cambia e chiede conferma prima di scaricare.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0update.ps1"
pause
