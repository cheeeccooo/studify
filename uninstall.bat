@echo off
rem Disinstalla Studify per Windows: doppio clic. Chiede cosa togliere e cosa tenere, poi conferma.
rem Si parte fuori dalla cartella e tutto su una riga: se la cartella viene cancellata, cmd non deve rileggere questo file.
cd /d "%TEMP%" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0uninstall.ps1" & pause & exit /b
