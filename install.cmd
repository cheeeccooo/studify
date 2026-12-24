<# : Windows. Le prime righe sono per cmd, che lancia PowerShell su questo stesso file: per PowerShell sono un commento.
@echo off
rem Prepara Windows per sviluppare Studify: doppio clic. Dice che cosa installerebbe e chiede conferma prima di farlo.
set "STUDIFY_SCRIPT=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command ". ([ScriptBlock]::Create([IO.File]::ReadAllText($env:STUDIFY_SCRIPT, [Text.Encoding]::UTF8)))"
set "rc=%errorlevel%"
if not defined CI if not defined STUDIFY_NO_PAUSE pause
exit /b %rc%
#>
# Prepara Windows per sviluppare Studify (chi lo usa soltanto scarica Studify-Setup.exe). Controlla che cosa c'è già
# (anche installato a mano, con MiKTeX invece di TeX Live), dice che cosa installerebbe e dove, e solo dopo la conferma
# installa ciò che manca, compila il gioco (Release e Debug, in build) e lancia le prove. Si può rilanciare.
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $env:STUDIFY_SCRIPT
Set-Location $Root
. "$Root\installer\programmi.ps1"      # Git, TeX, Poppler e Claude Code: le stesse regole del Setup

function Say($msg) { Write-Host "`n==> $msg" -ForegroundColor Yellow }
# Due giri sugli stessi passi: nel primo ($Plan) si descrivono, che cosa e dove; dopo la conferma si eseguono.
$Plan = $true
$Steps = 0
function Step([string]$what, [string]$where, [scriptblock]$action) {
    if ($script:Plan) {
        $script:Steps++
        Write-Host "  $($script:Steps). $what"
        Write-Host "     in: $where" -ForegroundColor DarkGray
    } else {
        Say $what
        $global:LASTEXITCODE = 0
        & $action
        if ($LASTEXITCODE) { Write-Host "Non riuscito: $what" -ForegroundColor Red; exit 1 }
    }
}

function Cmake-Ok {
    if (-not (Have cmake)) { return $false }
    $v = (cmake --version | Select-Object -First 1) -replace '[^0-9.]', ''
    try { return [version]($v.Split('.')[0..1] -join '.') -ge [version]'3.21' } catch { return $false }
}
function Cpp-Ok { [bool](VS-Path) }
Refresh-Path

Say "Controllo che cosa c'è già"
function Status($label, $ok) {
    if ($ok) { Write-Host "  c'è     $label" -ForegroundColor Green } else { Write-Host "  manca   $label" -ForegroundColor Red }
}
function Show-Status {
    Status 'Compilatore C++ (Visual Studio)' (Cpp-Ok)
    Status 'CMake 3.21+' (Cmake-Ok)
    foreach ($p in $Programs.Values) { Status $p.Name (& $p.Ok) }
}
Show-Status

# winget serve solo se c'è qualcosa da installare con lui
$NeedsWinget = $false
function Winget-Install([string]$what, [string]$where, [string]$id, [string[]]$extra = @()) {
    $script:NeedsWinget = $true
    Step $what $where { winget install --id $id -e --silent --accept-source-agreements --accept-package-agreements @extra }
}

function Install-All {
    foreach ($p in $Programs.Values) {
        if (& $p.Ok) { continue }
        $script:NeedsWinget = $true
        Step $p.Name $p.Where {
            & $p.Install
            Refresh-Path
            if (-not (& $p.Ok)) { $global:LASTEXITCODE = 1 }
        }
    }
    $vsComing = -not (Cpp-Ok)
    if ($vsComing) {
        Winget-Install 'Visual Studio Build Tools con il compilatore C++ e CMake (alcuni GB)' `
            "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools" 'Microsoft.VisualStudio.2022.BuildTools' @('--override',
            '--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
        if (-not $script:Plan) { Refresh-Path } # porta anche la sua CMake
    }
    # Visual Studio porta con sé CMake: a parte serve solo se manca anche dopo
    if (-not (Cmake-Ok) -and -not ($script:Plan -and $vsComing)) { Winget-Install 'CMake' "$env:ProgramFiles\CMake" 'Kitware.CMake' }
    if (-not $script:Plan) { Refresh-Path }
}

Say 'Che cosa farei'
Install-All
if ($Steps -eq 0) { Write-Host '  Non manca niente: non installo nulla.' }
Write-Host "  $($Steps + 1). Compilo Studify, Release e Debug, e lancio le prove del motore (la prima volta scarica raylib, MicroTeX e PDFium)"
Write-Host "     in: $Root\build\Release e $Root\build\Debug" -ForegroundColor DarkGray
$noWinget = $NeedsWinget -and -not (Have winget)
if ($noWinget) { Write-Host "  ! Per installare serve winget: installa 'App Installer' dal Microsoft Store." -ForegroundColor Red }

Write-Host "`nProcedo? [s/N] " -NoNewline
$answer = if ([Console]::IsInputRedirected) { [Console]::In.ReadLine() } else { Read-Host }
if ($answer -notmatch '^(s|si|sì|y|yes)$') {
    Write-Host "Non ho toccato niente."
    exit 0
}
if ($noWinget) {
    Write-Host "Senza winget non posso installare ciò che manca: installa 'App Installer' dal Microsoft Store, poi rilancia install.cmd" -ForegroundColor Red
    exit 1
}

$Plan = $false
Install-All

# Prima c'era una sola cartella di lavoro di CMake, direttamente in build: via tutto quello che non è
# build\cmake, build\Release e build\Debug
if (Test-Path 'build\CMakeCache.txt') {
    Get-ChildItem build -Force | Where-Object { $_.Name -notin 'cmake', 'Release', 'Debug' } | Remove-Item -Recurse -Force
}
foreach ($config in 'Release', 'Debug') {
    Say "Compilo Studify ($config)"
    & "$Root\build.cmd" $config
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}

Say 'Le prove del motore'
& "$Root\build.cmd" release prove
if ($LASTEXITCODE) { Write-Host "Qualche prova non è passata: il gioco si apre lo stesso." -ForegroundColor Red }

Say 'Riepilogo'
Show-Status
Write-Host "`nPer giocare: doppio clic su avvia.cmd, o su build\Release\Studify.exe"
Write-Host "Se non l'hai mai fatto, apri un terminale e lancia 'claude' una volta per fare il login."
