@echo off
rem Ricompila se serve e apre Studify: doppio clic per la versione Release, "avvia.cmd debug" per quella Debug.
setlocal
set "ROOT=%~dp0"
set "CONFIG=Release"
if /i "%~1"=="release" (
  shift /1
) else if /i "%~1"=="debug" (
  set "CONFIG=Debug"
  shift /1
)
if not exist "%ROOT%build\cmake\%CONFIG%\CMakeCache.txt" (
  echo Prima lancia install.cmd
  if not defined STUDIFY_NO_PAUSE pause
  exit /b 1
)
rem Se non si compila (per esempio perche' Studify e' gia' aperto) si apre l'ultima versione compilata
call "%ROOT%build.cmd" %CONFIG% >nul || echo Compilazione non riuscita: apro l'ultima versione compilata
if not exist "%ROOT%build\%CONFIG%\Studify.exe" (
  echo Non c'e' una versione compilata: rilancia install.cmd
  if not defined STUDIFY_NO_PAUSE pause
  exit /b 1
)
start "" "%ROOT%build\%CONFIG%\Studify.exe" %1 %2 %3 %4 %5 %6 %7 %8 %9
