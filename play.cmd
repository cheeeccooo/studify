@echo off
rem Ricompila se serve e avvia Studify: doppio clic per la versione Release, "play.cmd debug" per quella Debug.
rem L'app compilata sta in build\Release e build\Debug, ognuna con il suo Studify.exe.
cd /d "%~dp0"
set "config=Release"
if /i "%~1"=="debug" set "config=Debug"
if not exist "build\cmake\%config%\CMakeCache.txt" (
  echo Prima lancia install.cmd
  pause
  exit /b 1
)
rem Senza CMake nel PATH (quella di Visual Studio non c'e' fuori dall'installer) si apre l'ultima versione compilata
where cmake >nul 2>nul && cmake --build "build\cmake\%config%" --config %config% --target studify >nul
if not exist "build\%config%\Studify.exe" (
  echo Compilazione non riuscita: rilancia install.cmd
  pause
  exit /b 1
)
start "" "build\%config%\Studify.exe"
