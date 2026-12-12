<# : Windows. Le prime righe sono per cmd, che lancia PowerShell su questo stesso file: per PowerShell sono un commento.
@echo off
rem Installer di Studify per Windows: doppio clic. Dice cosa installerebbe e chiede conferma prima di farlo.
set "STUDIFY_SCRIPT=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command ". ([ScriptBlock]::Create([IO.File]::ReadAllText($env:STUDIFY_SCRIPT, [Text.Encoding]::UTF8)))"
set "rc=%errorlevel%"
if not defined CI if not defined STUDIFY_NO_PAUSE pause
exit /b %rc%
#>
# Installer di Studify per Windows. Controlla cosa c'è già (anche installato a mano, con MiKTeX invece di
# TeX Live, con npm invece di winget), dice cosa installerebbe e dove, e solo dopo la conferma installa ciò
# che manca, compila il gioco (Release e Debug, in build) e lancia i test. Si può rilanciare quante volte si vuole.
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $env:STUDIFY_SCRIPT
Set-Location $Root

function Say($msg) { Write-Host "`n==> $msg" -ForegroundColor Yellow }
function Have($cmd) { [bool](Get-Command $cmd -ErrorAction SilentlyContinue) }
# Due giri sugli stessi passi: nel primo ($Plan) si descrivono, cosa e dove; dopo la conferma si eseguono.
# Ciò che installa Studify si annota in .installati ($record, "tipo<TAB>argomenti"): uninstall.cmd propone
# di togliere solo quello, mai ciò che c'era già.
$Plan = $true
$Steps = 0
$Manifest = Join-Path $Root '.installati'
function Record([string]$kind, [string]$args_) { Add-Content -Path $script:Manifest -Value "$kind`t$args_" -Encoding utf8 }
function Step([string]$what, [string]$where, [scriptblock]$action, [string]$record = '') {
    if ($script:Plan) {
        $script:Steps++
        Write-Host "  $($script:Steps). $what"
        Write-Host "     in: $where" -ForegroundColor DarkGray
    } else {
        Say $what
        $global:LASTEXITCODE = 0
        & $action
        if ($LASTEXITCODE) { Write-Host "Non riuscito: $what" -ForegroundColor Red; exit 1 }
        if ($record) { $kind, $rest = $record -split ' ', 2; Record $kind $rest }
    }
}

function Poppler-Bin {
    Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\oschwartz10612.Poppler_*\*\Library\bin" -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
}
function VS-Path {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $null }
    & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
# Il PATH aggiornato, più gli strumenti installati ma fuori dal PATH di questa sessione
function Refresh-Path {
    $machine = [Environment]::GetEnvironmentVariable('Path', 'Machine')
    $user = [Environment]::GetEnvironmentVariable('Path', 'User')
    $env:Path = "$machine;$user"
    $extra = @("$env:USERPROFILE\.local\bin", "$env:APPDATA\npm",
               "$env:ProgramFiles\MiKTeX\miktex\bin\x64", "$env:LOCALAPPDATA\Programs\MiKTeX\miktex\bin\x64")
    $tl = Get-ChildItem 'C:\texlive\*\bin\windows', 'C:\texlive\*\bin\win64', 'C:\texlive\*\bin\win32' -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName | Select-Object -Last 1
    if ($tl) { $extra += $tl.FullName }
    # La CMake che arriva con Visual Studio
    $vs = VS-Path
    if ($vs) { $extra += "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin" }
    foreach ($d in $extra) { if ((Test-Path $d) -and ($env:Path -notlike "*$d*")) { $env:Path = "$env:Path;$d" } }
    # Poppler davanti a TeX Live: il suo pdftoppm è quello che Claude Code deve trovare
    $pop = Poppler-Bin
    if ($pop) { $env:Path = "$pop;$env:Path" }
}

# Claude Code legge le pagine dei PDF con `pdftoppm -jpeg`. Il pdftoppm di TeX Live non ha il JPEG:
# con quello ogni PDF risulta "protetto da password" e il Demiurgo costruisce world vuoti.
function Pdftoppm-Ok {
    if (-not (Have pdftoppm)) { return $false }
    $help = cmd /c "pdftoppm -h 2>&1" | Out-String
    return $help -match '-jpeg'
}
function Cmake-Ok {
    if (-not (Have cmake)) { return $false }
    $v = (cmake --version | Select-Object -First 1) -replace '[^0-9.]', ''
    try { return [version]($v.Split('.')[0..1] -join '.') -ge [version]'3.21' } catch { return $false }
}
function Cpp-Ok { [bool](VS-Path) }
# File LaTeX che usano Demiurgo ed Enigmista, ciascuno con il pacchetto (TeX Live e MiKTeX) che lo contiene
$TexFiles = [ordered]@{ 'standalone.cls' = 'standalone'; 'varwidth.sty' = 'varwidth'; 'amsmath.sty' = 'amsmath'
    'amssymb.sty' = 'amsfonts'; 'amsthm.sty' = 'amscls'; 'enumitem.sty' = 'enumitem'; 'geometry.sty' = 'geometry'
    'graphicx.sty' = 'graphics'; 'tikz.sty' = 'pgf'; 'ecrm1000.tfm' = 'ec' }
function Tex-Missing {
    $out = @()
    foreach ($f in $TexFiles.Keys) {
        $found = if (Have kpsewhich) { cmd /c "kpsewhich $f 2>nul" } else { $null }
        if (-not $found) { $out += $TexFiles[$f] }
    }
    return $out
}
function Is-MiKTeX { (Have initexmf) -or ((Get-Command pdflatex -ErrorAction SilentlyContinue).Source -like '*MiKTeX*') }
function Tex-Root {
    $pdflatex = (Get-Command pdflatex -ErrorAction SilentlyContinue).Source
    if ($pdflatex) { return Split-Path (Split-Path (Split-Path $pdflatex)) }
    return 'C:\texlive\<anno>'
}
function Add-TeX-Packages([string[]]$pkgs) {
    if (-not $pkgs) { return }
    $what = "Pacchetti LaTeX che mancano: $($pkgs -join ' ')"
    if (Is-MiKTeX) {
        Step $what "$(Tex-Root) (con MiKTeX)" {
            foreach ($p in $pkgs) {
                if (Have miktex) { miktex packages install $p } else { mpm --install=$p }
            }
        } "miktex $($pkgs -join ' ')"
    } else {
        Step $what "$(Tex-Root)\texmf-dist (con tlmgr)" { tlmgr install @pkgs } "tlmgr $($pkgs -join ' ')"
    }
}

Refresh-Path

Say "Controllo cosa c'è già"
function Status($label, $ok) {
    if ($ok) { Write-Host "  c'è     $label" -ForegroundColor Green } else { Write-Host "  manca   $label" -ForegroundColor Red }
}
Status 'Git (serve a Claude Code)' (Have git)
Status 'Compilatore C++ (Visual Studio)' (Cpp-Ok)
Status 'CMake 3.21+' (Cmake-Ok)
Status 'TeX (pdflatex: TeX Live o MiKTeX)' (Have pdflatex)
Status 'Pacchetti LaTeX (standalone, amsmath, enumitem, TikZ, ...)' ((Have pdflatex) -and -not (Tex-Missing))
Status 'latexmk (facoltativo: senza, si usa pdflatex)' (Have latexmk)
Status 'Poppler (pdftoppm con JPEG)' (Pdftoppm-Ok)
Status 'Claude Code' (Have claude)

# winget serve solo se c'è qualcosa da installare con lui
$NeedsWinget = $false
function Winget-Install([string]$what, [string]$where, [string]$id, [string[]]$extra = @()) {
    $script:NeedsWinget = $true
    Step $what $where { winget install --id $id -e --silent --accept-source-agreements --accept-package-agreements @extra } "winget $id"
}

function Install-All {
    if (-not (Have git)) { Winget-Install 'Git (serve a Claude Code)' "$env:ProgramFiles\Git" 'Git.Git' }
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

    if (-not (Have pdflatex)) {
        Step 'TeX Live, schema di base (poi solo i pacchetti che servono)' 'C:\texlive\<anno>' {
            $tmp = Join-Path $env:TEMP 'studify-texlive'
            New-Item -ItemType Directory -Force $tmp | Out-Null
            Invoke-WebRequest 'https://mirror.ctan.org/systems/texlive/tlnet/install-tl.zip' -OutFile "$tmp\install-tl.zip"
            Expand-Archive "$tmp\install-tl.zip" -DestinationPath $tmp -Force
            $dir = Get-ChildItem $tmp -Directory -Filter 'install-tl-*' | Select-Object -First 1
            & "$($dir.FullName)\install-tl-windows.bat" -no-gui -no-interaction -scheme scheme-basic
            Refresh-Path
            Record 'texlive' (Tex-Root)
        }
    }
    $texPkgs = @(Tex-Missing)
    # latexmk ha bisogno di Perl: TeX Live lo porta con sé, MiKTeX no (lì si usa pdflatex)
    if (-not (Have latexmk) -and -not (Is-MiKTeX)) { $texPkgs += 'latexmk' }
    Add-TeX-Packages $texPkgs

    if (-not (Pdftoppm-Ok)) {
        if (-not (Poppler-Bin)) {
            Winget-Install 'Poppler (Claude Code lo usa per leggere i PDF)' "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" 'oschwartz10612.Poppler'
        }
        # Il pdftoppm di TeX Live non produce JPEG: quello di Poppler deve venire prima
        Step "Poppler in testa al PATH, prima di TeX Live" 'variabile PATH del tuo utente' {
            $pop = Poppler-Bin
            if ($pop) {
                $parts = [Environment]::GetEnvironmentVariable('Path', 'User') -split ';' |
                    Where-Object { $_ -and ($_.TrimEnd('\') -ne $pop.TrimEnd('\')) }
                [Environment]::SetEnvironmentVariable('Path', ((@($pop) + $parts) -join ';'), 'User')
                Record 'path' $pop
            }
        }
        if (-not $script:Plan) { Refresh-Path }
    }

    if (-not (Have claude)) {
        Winget-Install 'Claude Code' "$env:LOCALAPPDATA\Microsoft\WinGet\Packages, comando in ...\WinGet\Links" 'Anthropic.ClaudeCode'
        if (-not $script:Plan) { Refresh-Path }
    }
}

Say 'Cosa farei'
Install-All
if ($Steps -eq 0) { Write-Host '  Non manca niente: non installo nulla.' }
Write-Host "  $($Steps + 1). Compilo Studify, Release e Debug, e lancio i test (la prima volta scarica raylib, nlohmann/json e PDFium)"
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
if (-not (Pdftoppm-Ok)) {
    $where = (Get-Command pdftoppm -ErrorAction SilentlyContinue).Source
    Write-Host "Il pdftoppm nel PATH ($where) non produce JPEG: Claude Code non leggera' i PDF." -ForegroundColor Red
    Write-Host "Probabilmente TeX Live e' nel PATH di sistema: sposta la cartella bin di Poppler prima di TeX Live." -ForegroundColor Red
}

# Fino alla V1.1 c'era una sola cartella di lavoro di CMake, direttamente in build: via tutto quello che non è
# build\cmake, build\Release e build\Debug
if (Test-Path 'build\CMakeCache.txt') {
    Get-ChildItem build -Force | Where-Object { $_.Name -notin 'cmake', 'Release', 'Debug' } | Remove-Item -Recurse -Force
}
foreach ($config in 'Release', 'Debug') {
    Say "Compilo Studify ($config)"
    cmake -S . -B "build\cmake\$config"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cmake --build "build\cmake\$config" --config $config
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
ctest --test-dir build\cmake\Release -C Release --output-on-failure

Say 'Riepilogo'
Status 'Compilatore C++ (Visual Studio)' (Cpp-Ok)
Status 'CMake 3.21+' (Cmake-Ok)
Status 'TeX (pdflatex)' (Have pdflatex)
Status 'Pacchetti LaTeX' ((Have pdflatex) -and -not (Tex-Missing))
Status 'Poppler (pdftoppm con JPEG)' (Pdftoppm-Ok)
Status 'Claude Code' (Have claude)
Write-Host "`nPer giocare: doppio clic su play.cmd, o su build\Release\Studify.exe (la cartella build\Release si può spostare dove vuoi)"
Write-Host "I tuoi dati stanno in $env:APPDATA\Studify."
Write-Host "Se non l'hai mai fatto, apri un terminale e lancia 'claude' una volta per fare il login."
