# Installer di Studify per Windows: installa ciò che manca con winget, compila il gioco e lancia i test.
# Si può rilanciare quante volte si vuole: salta tutto ciò che è già presente.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

function Say($msg) { Write-Host "`n==> $msg" -ForegroundColor Yellow }
function Have($cmd) { [bool](Get-Command $cmd -ErrorAction SilentlyContinue) }
function Refresh-Path {
    $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' +
                [Environment]::GetEnvironmentVariable('Path', 'User')
    # TeX Live potrebbe non essere ancora nel PATH di questa sessione
    $tl = Get-ChildItem 'C:\texlive\*\bin\windows' -Directory -ErrorAction SilentlyContinue | Sort-Object FullName | Select-Object -Last 1
    if ($tl) { $env:Path = "$($tl.FullName);$env:Path" }
    # Poppler davanti a TeX Live: il suo pdftoppm è quello che Claude Code deve trovare
    $pop = Poppler-Bin
    if ($pop) { $env:Path = "$pop;$env:Path" }
    $env:Path = "$env:USERPROFILE\.local\bin;$env:Path"
}
function Poppler-Bin {
    Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\oschwartz10612.Poppler_*\*\Library\bin" -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
}
# Claude Code legge le pagine dei PDF con `pdftoppm -jpeg`. Il pdftoppm di TeX Live non ha il JPEG:
# con quello ogni PDF risulta "protetto da password" e il Demiurgo costruisce world vuoti.
function Pdftoppm-Ok {
    if (-not (Have pdftoppm)) { return $false }
    $help = cmd /c "pdftoppm -h 2>&1" | Out-String
    return $help -match '-jpeg'
}
function Put-First-In-UserPath($dir) {
    $parts = [Environment]::GetEnvironmentVariable('Path', 'User') -split ';' | Where-Object { $_ -and ($_.TrimEnd('\') -ne $dir.TrimEnd('\')) }
    [Environment]::SetEnvironmentVariable('Path', ((@($dir) + $parts) -join ';'), 'User')
}
function Winget-Install($id, [string[]]$extra = @()) {
    winget install --id $id -e --silent --accept-source-agreements --accept-package-agreements @extra
}
function Has-CppCompiler {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $false }
    $path = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    return [bool]$path
}

if (-not (Have winget)) {
    Write-Host "Serve winget: installa 'App Installer' dal Microsoft Store, poi rilancia install.bat" -ForegroundColor Red
    exit 1
}
Refresh-Path

if (-not (Have git)) { Say 'Installo Git'; Winget-Install 'Git.Git' }
if (-not (Have cmake)) { Say 'Installo CMake'; Winget-Install 'Kitware.CMake' }
if (-not (Has-CppCompiler)) {
    Say 'Installo Visual Studio Build Tools con il compilatore C++ (alcuni GB)'
    Winget-Install 'Microsoft.VisualStudio.2022.BuildTools' @('--override',
        '--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
}
Refresh-Path

if (-not ((Have latexmk) -and (Have pdflatex))) {
    Say 'Installo TeX Live (scheme medium + pacchetti per matematica, ci vuole un po)'
    $tmp = Join-Path $env:TEMP 'studify-texlive'
    New-Item -ItemType Directory -Force $tmp | Out-Null
    Invoke-WebRequest 'https://mirror.ctan.org/systems/texlive/tlnet/install-tl.zip' -OutFile "$tmp\install-tl.zip"
    Expand-Archive "$tmp\install-tl.zip" -DestinationPath $tmp -Force
    $dir = Get-ChildItem $tmp -Directory -Filter 'install-tl-*' | Select-Object -First 1
    & "$($dir.FullName)\install-tl-windows.bat" -no-gui -no-interaction -scheme scheme-medium
    Refresh-Path
    tlmgr install collection-latexextra collection-mathscience collection-langitalian latexmk
}

if (-not (Pdftoppm-Ok)) {
    if (-not (Poppler-Bin)) { Say 'Installo Poppler (Claude Code lo usa per leggere i PDF)'; Winget-Install 'oschwartz10612.Poppler' }
    $pop = Poppler-Bin
    if ($pop) { Say 'Metto Poppler nel PATH prima di TeX Live'; Put-First-In-UserPath $pop }
    Refresh-Path
}
if (-not (Pdftoppm-Ok)) {
    $where = (Get-Command pdftoppm -ErrorAction SilentlyContinue).Source
    Write-Host "Il pdftoppm nel PATH ($where) non produce JPEG: Claude Code non leggera' i PDF." -ForegroundColor Red
    Write-Host "Probabilmente TeX Live e' nel PATH di sistema: sposta la cartella bin di Poppler prima di TeX Live." -ForegroundColor Red
}

if (-not (Have claude)) { Say 'Installo Claude Code'; Winget-Install 'Anthropic.ClaudeCode'; Refresh-Path }

Say 'Compilo Studify (la prima volta scarica raylib e nlohmann/json)'
cmake -S . -B build
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build build --config Release
if ($LASTEXITCODE) { exit $LASTEXITCODE }
ctest --test-dir build -C Release --output-on-failure

Say 'Riepilogo'
foreach ($c in @(@('cmake', 'CMake'), @('latexmk', 'TeX Live (latexmk)'), @('pdflatex', 'TeX Live (pdflatex)'), @('claude', 'Claude Code'))) {
    if (Have $c[0]) { Write-Host "  OK  $($c[1])" -ForegroundColor Green } else { Write-Host "  NO  $($c[1])" -ForegroundColor Red }
}
if (Pdftoppm-Ok) { Write-Host "  OK  Poppler (pdftoppm con JPEG)" -ForegroundColor Green } else { Write-Host "  NO  Poppler (pdftoppm con JPEG)" -ForegroundColor Red }
Write-Host "`nPer giocare: doppio clic su play.bat"
Write-Host "Se non l'hai mai fatto, apri un terminale e lancia 'claude' una volta per fare il login."
