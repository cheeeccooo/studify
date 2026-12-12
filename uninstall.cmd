<# : Windows. Le prime righe sono per cmd, che lancia PowerShell su questo stesso file: per PowerShell sono un commento.
@echo off
rem Disinstalla Studify per Windows: doppio clic. Chiede cosa togliere e cosa tenere, poi conferma.
rem Si parte fuori dalla cartella e tutto su una riga: se la cartella viene cancellata, cmd non deve rileggere questo file.
set "STUDIFY_SCRIPT=%~f0" & cd /d "%TEMP%" & powershell -NoProfile -ExecutionPolicy Bypass -Command ". ([ScriptBlock]::Create([IO.File]::ReadAllText($env:STUDIFY_SCRIPT, [Text.Encoding]::UTF8)))" & (if not defined CI if not defined STUDIFY_NO_PAUSE pause) & exit /b
#>
# Disinstalla Studify (Windows). Chiede pezzo per pezzo cosa togliere e cosa tenere, riepiloga e solo dopo
# la conferma esegue. Dei programmi esterni propone di togliere solo ciò che ha installato Studify (annotato
# da install.cmd in .installati), mai ciò che c'era già.
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $env:STUDIFY_SCRIPT
Set-Location $Root

function Say($msg) { Write-Host "`n==> $msg" -ForegroundColor Yellow }
function Ask($question) {
    Write-Host "$question [s/N] " -NoNewline
    $a = if ([Console]::IsInputRedirected) { [Console]::In.ReadLine() } else { Read-Host }
    return $a -match '^(s|si|sì|y|yes)$'
}
function Size([string[]]$paths) {
    $bytes = 0
    foreach ($p in $paths) {
        if (Test-Path $p) { $bytes += (Get-ChildItem $p -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum }
    }
    if ($bytes -ge 1GB) { return '{0:N1} GB' -f ($bytes / 1GB) }
    if ($bytes -ge 1MB) { return '{0:N0} MB' -f ($bytes / 1MB) }
    return '{0:N0} KB' -f ($bytes / 1KB)
}

if (Get-Process studify, studify_demiurge -ErrorAction SilentlyContinue) {
    Write-Host "Studify (o il Demiurgo da terminale) è aperto: chiudilo e rilancia uninstall.cmd"
    exit 1
}

# Le scelte: cosa togliere (descrizione, azione, riga di .installati da cancellare dopo) e cosa resta
$remove = New-Object System.Collections.ArrayList
$keep = New-Object System.Collections.ArrayList
function Plan-Remove([string]$what, [scriptblock]$action, [string]$line = '') {
    [void]$script:remove.Add([pscustomobject]@{ What = $what; Action = $action; Line = $line })
}
function Choose([string]$what, [string]$question, [scriptblock]$action, [string]$line = '') {
    if (Ask "  $what. $question") { Plan-Remove $what $action $line } else { [void]$script:keep.Add($what) }
}

# ---------------------------------------------------------------- programmi installati da Studify
Say 'Programmi che Studify ha installato'
$manifest = Join-Path $Root '.installati'
$lines = if (Test-Path $manifest) { @(Get-Content $manifest -Encoding utf8 | Where-Object { $_ }) } else { @() }
if ($lines.Count -eq 0) {
    Write-Host '  Nessuno: compilatore, CMake, TeX, Poppler e Claude Code c''erano già prima di Studify (o li hai'
    Write-Host '  installati prima che l''installer tenesse il conto). Non li tocco.'
}
foreach ($line in $lines) {
    $kind, $arg = $line -split "`t", 2
    switch ($kind) {
        'winget' {
            $names = @{ 'Git.Git' = 'Git'; 'Microsoft.VisualStudio.2022.BuildTools' = 'Visual Studio Build Tools (compilatore C++)'
                'Kitware.CMake' = 'CMake'; 'oschwartz10612.Poppler' = 'Poppler'; 'Anthropic.ClaudeCode' = 'Claude Code' }
            $name = if ($names[$arg]) { $names[$arg] } else { $arg }
            $note = if ($arg -eq 'Anthropic.ClaudeCode') { 'Lo tolgo? (login e impostazioni in .claude restano)' } else { 'Lo tolgo? (attenzione se lo usi anche per altro)' }
            $id = $arg
            Choose "$name, installato con winget" $note { winget uninstall --id $id -e --silent }.GetNewClosure() $line
        }
        'texlive' {
            $dir = $arg
            Choose "TeX Live ($dir), con tutti i pacchetti LaTeX" 'Lo tolgo?' { tlmgr uninstall --all --force; Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue }.GetNewClosure() $line
        }
        'tlmgr' {
            $pkgs = $arg -split ' '
            Choose "Pacchetti LaTeX aggiunti a TeX Live: $arg" 'Li tolgo? (servono solo a Studify se il TeX lo usi per altro)' { tlmgr remove @pkgs }.GetNewClosure() $line
        }
        'miktex' {
            $pkgs = $arg -split ' '
            Choose "Pacchetti LaTeX aggiunti a MiKTeX: $arg" 'Li tolgo? (servono solo a Studify se il TeX lo usi per altro)' {
                foreach ($p in $pkgs) { if (Get-Command miktex -ErrorAction SilentlyContinue) { miktex packages remove $p } else { mpm --uninstall=$p } }
            }.GetNewClosure() $line
        }
        'path' {
            $dir = $arg
            Choose "Poppler nel PATH del tuo utente ($dir)" 'Lo tolgo dal PATH?' {
                $parts = [Environment]::GetEnvironmentVariable('Path', 'User') -split ';' | Where-Object { $_ -and ($_.TrimEnd('\') -ne $dir.TrimEnd('\')) }
                [Environment]::SetEnvironmentVariable('Path', ($parts -join ';'), 'User')
            }.GetNewClosure() $line
        }
    }
}

# ---------------------------------------------------------------- Studify e i tuoi dati
Say 'Studify e i tuoi dati'
# I dati stanno nella cartella dell'app (src/core/paths.cpp), fuori dal codice
$Data = if ($env:STUDIFY_DATA_DIR) { $env:STUDIFY_DATA_DIR } else { Join-Path $env:APPDATA 'Studify' }
$backup = ''
if (Ask "  Tutta la cartella di Studify ($Root, $(Size $Root)): codice e gioco compilato. La cancello?") {
    # Fuori dalla cartella: Windows non cancella una cartella in uso
    Plan-Remove "Tutta la cartella di Studify ($Root)" { Set-Location $env:TEMP; Remove-Item -Recurse -Force $Root }.GetNewClosure()
} else {
    [void]$keep.Add("La cartella di Studify con il codice ($Root)")
    if (Test-Path (Join-Path $Root 'build')) {
        Choose "Il gioco compilato (build, $(Size (Join-Path $Root 'build'))): si rifà con install.cmd" 'Lo cancello?' { Remove-Item -Recurse -Force (Join-Path $Root 'build') }.GetNewClosure()
    }
    # Fino alla V1.1 i dati stavano nella cartella del codice: l'app li ha copiati nella sua al primo avvio
    $old = @('worlds', 'quick', 'save' | ForEach-Object { Join-Path $Root $_ } |
        Where-Object { (Test-Path $_) -and (Get-ChildItem $_ -Force | Where-Object { $_.Name -ne '.gitkeep' }) })
    if ($old.Count -gt 0 -and (Test-Path $Data)) {
        Choose "La copia vecchia dei dati nella cartella del codice ($(Size $old)), già portata in $Data" 'La cancello?' {
            $old | Remove-Item -Recurse -Force
        }.GetNewClosure()
    }
}
if (Test-Path $Data) {
    $worlds = @(Get-ChildItem (Join-Path $Data 'slot*\worlds'), (Join-Path $Data 'slot*\quick'), (Join-Path $Data 'worlds'), (Join-Path $Data 'quick') -Directory -ErrorAction SilentlyContinue)
    $what = "I tuoi dati in $Data ($(Size $Data)): i tre file di salvataggio, con $($worlds.Count) world e partite rapide, profili, statistiche, impostazioni, chat"
    if (Ask "  $what. Li cancello? (non si recuperano)") {
        $dest = Join-Path $HOME "Studify-dati-$(Get-Date -Format 'yyyy-MM-dd')"
        if (Ask "  Prima ne faccio una copia in $($dest)?") {
            $backup = $dest
            Plan-Remove "$($what): spostati in $dest" { Move-Item $Data $dest }.GetNewClosure()
        } else {
            Plan-Remove $what { Remove-Item -Recurse -Force $Data }.GetNewClosure()
        }
    } else { [void]$keep.Add($what) }
}

# ---------------------------------------------------------------- riepilogo e conferma
Say 'Riepilogo'
if ($remove.Count -eq 0) {
    Write-Host '  Non hai scelto niente da togliere: non faccio nulla.'
    exit 0
}
Write-Host '  Tolgo:'
$remove | ForEach-Object { Write-Host "    - $($_.What)" }
if ($keep.Count -gt 0) {
    Write-Host '  Tengo:'
    $keep | ForEach-Object { Write-Host "    - $_" }
}
Write-Host ''
if (-not (Ask 'Procedo?')) {
    Write-Host 'Non ho toccato niente.'
    exit 0
}

foreach ($r in $remove) {
    Say $r.What
    try {
        $global:LASTEXITCODE = 0
        & $r.Action
        if ($LASTEXITCODE) { throw "codice $LASTEXITCODE" }
        # Tolto: non si ripropone la prossima volta
        if ($r.Line -and (Test-Path $manifest)) {
            $rest = @(Get-Content $manifest -Encoding utf8 | Where-Object { $_ -and $_ -ne $r.Line })
            Set-Content $manifest $rest -Encoding utf8
        }
    } catch {
        Write-Host "  Non riuscito ($_): lo puoi togliere a mano." -ForegroundColor Red
    }
}
Say 'Fatto'
if ($backup) { Write-Host "I tuoi dati sono in $($backup): per riprenderli, rimettili in $Data." }
