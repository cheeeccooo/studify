@echo off
rem Ricompila se serve e avvia Studify.
cd /d "%~dp0"
if not exist build (
  echo Prima lancia install.bat
  pause
  exit /b 1
)
cmake --build build --config Release >nul
if exist "build\Release\studify.exe" (start "" "build\Release\studify.exe") else (start "" "build\studify.exe")
