# More Saved Outfits and Rename installer.
# Finds LMB / VODKA / other VISE installs, then copies (or removes) the mod's 2 files.
# It only touches these files:
#   plugins\saved_outfits.asi, plugins\saved_outfits.txt (kept on update: it holds your settings), plugins\saved_outfits.log
# plugins\saved_outfits_names.txt (the names you typed) is never removed.
# It never starts the game, never downloads anything and never changes other files.
param(
    [string]$Target,          # install folder (skips the menu)
    [switch]$Uninstall,
    [switch]$Yes,             # no questions (with -Target)
    [string[]]$SearchRoot,    # extra folders to search (also used by tests)
    [switch]$NoDefaultSearch  # search only -SearchRoot (tests)
)
$ErrorActionPreference = 'Stop'
$PackageDir = Split-Path -Parent $PSScriptRoot
$Files = @('plugins\saved_outfits.asi', 'plugins\saved_outfits.txt')

function Say([string]$t, [string]$c = 'Gray') { Write-Host $t -ForegroundColor $c }

# ------------------------------------------------------------------ detection
# A VISE install folder is the folder of the game runner exe (VISE loads from there):
#   LMB:   <LMB>\bin\larp*.exe          (not larp-launcher.exe, which is the desktop launcher)
#   VODKA: <VODKA>\vodka.exe
#   other: larp*.exe / victory*.exe ... next to vise_core.dll
function Get-RunnerKind([string]$Dir) {
    if (-not [IO.Directory]::Exists($Dir)) { return $null }
    $exes = @(Get-ChildItem -LiteralPath $Dir -Filter '*.exe' -File -ErrorAction SilentlyContinue | ForEach-Object { $_.Name.ToLower() })
    # VODKA: the runner is vodka.exe (setup / launcher / downloaded installers are not)
    if ($exes -contains 'vodka.exe') { return 'VODKA' }
    if ($exes | Where-Object { $_ -like 'larp*.exe' -and $_ -notlike 'larp-launcher*' }) {
        $parent = Split-Path -Parent $Dir
        if ((Split-Path -Leaf $Dir) -ieq 'bin' -and $parent -and [IO.File]::Exists((Join-Path $parent 'larp-launcher.exe'))) { return 'LMB' }
        return 'larp'
    }
    if ([IO.File]::Exists((Join-Path $Dir 'vise_core.dll')) -and ($exes | Where-Object { $_ -like 'victory*.exe' -or $_ -like 'minixs*.exe' })) { return 'runner' }
    return $null
}

$script:Found = [ordered]@{}
function Add-Candidate([string]$Dir) {
    if ([string]::IsNullOrWhiteSpace($Dir)) { return }
    try { $Dir = [IO.Path]::GetFullPath($Dir).TrimEnd('\') } catch { return }
    if ($script:Found.Contains($Dir.ToLower())) { return }
    $kind = Get-RunnerKind $Dir
    if ($kind) { $script:Found[$Dir.ToLower()] = [pscustomobject]@{ Dir = $Dir; Kind = $kind } }
}
function Inspect([string]$Dir) {  # the folder itself, its bin\, and LMB's launcher folder
    if ([string]::IsNullOrWhiteSpace($Dir) -or -not [IO.Directory]::Exists($Dir)) { return }
    Add-Candidate $Dir
    Add-Candidate (Join-Path $Dir 'bin')
}
function Find-Installs {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    foreach ($r in $SearchRoot) { Inspect $r; Get-ChildItem -LiteralPath $r -Directory -ErrorAction SilentlyContinue | ForEach-Object { Inspect $_.FullName } }
    if ($NoDefaultSearch) { return }
    # VODKA launcher settings
    try {
        $cfg = [IO.File]::ReadAllText((Join-Path $env:APPDATA 'app.skuza.vodka\launcher-config.json')) | ConvertFrom-Json
        if ($cfg.paths.larpExe) { Inspect (Split-Path -Parent $cfg.paths.larpExe) }
    } catch {}
    # running runner processes
    Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -like 'larp*' -or $_.ProcessName -like 'vodka*' } |
        ForEach-Object { try { Inspect (Split-Path -Parent $_.Path) } catch {} }
    # around this package, and common user folders (one level deep)
    $roots = @((Split-Path -Parent $PackageDir), [Environment]::GetFolderPath('Desktop'),
               (Join-Path $env:USERPROFILE 'Downloads'), [Environment]::GetFolderPath('MyDocuments'))
    foreach ($root in $roots) {
        if ($sw.ElapsedMilliseconds -gt 4000) { break }
        Inspect $root
        Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue | Select-Object -First 80 | ForEach-Object { Inspect $_.FullName }
    }
    # fixed drives: top folders, and one level below folders that look like games / mods
    foreach ($drv in [IO.DriveInfo]::GetDrives() | Where-Object { $_.DriveType -eq 'Fixed' -and $_.IsReady }) {
        foreach ($td in Get-ChildItem -LiteralPath $drv.RootDirectory.FullName -Directory -ErrorAction SilentlyContinue) {
            if ($sw.ElapsedMilliseconds -gt 8000) { break }
            Inspect $td.FullName
            if ($td.Name -match '(?i)gta|game|lmb|larp|vodka|vise|mod|desktop') {
                Get-ChildItem -LiteralPath $td.FullName -Directory -ErrorAction SilentlyContinue | Select-Object -First 80 | ForEach-Object { Inspect $_.FullName }
            }
        }
    }
}

function Get-ViseState([string]$Dir) {
    $core = [IO.File]::Exists((Join-Path $Dir 'vise_core.dll'))
    if (-not $core) { return 'no VISE' }
    if (-not [IO.File]::Exists((Join-Path $Dir 'ViceHook.dll'))) { return 'VISE without its ViceHook.dll' }
    return 'VISE ready'
}
function Test-Installed([string]$Dir) { [IO.File]::Exists((Join-Path $Dir 'plugins\saved_outfits.asi')) }

function Test-GameRunning([string]$Dir) {
    foreach ($p in Get-Process -ErrorAction SilentlyContinue) {
        try { if ($p.Path -and (Split-Path -Parent $p.Path) -ieq $Dir) { return $true } } catch {}
    }
    return $false
}

# ------------------------------------------------------------------ actions
function Install-To([string]$Dir) {
    foreach ($f in $Files) {
        if (-not [IO.File]::Exists((Join-Path $PackageDir $f))) { throw "Missing file in the package: $f. Extract the whole zip first." }
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $Dir 'plugins') | Out-Null
    foreach ($f in $Files) {
        if ($f -like '*.txt' -and [IO.File]::Exists((Join-Path $Dir $f))) { Say "  kept your $f"; continue }
        Copy-Item -LiteralPath (Join-Path $PackageDir $f) -Destination (Join-Path $Dir $f) -Force
        Say "  copied $f"
    }
}
function Uninstall-From([string]$Dir) {
    foreach ($f in $Files + @('plugins\saved_outfits.log')) {
        $p = Join-Path $Dir $f
        if ([IO.File]::Exists($p)) { Remove-Item -LiteralPath $p -Force; Say "  removed $f" }
    }
    if ([IO.File]::Exists((Join-Path $Dir 'plugins\saved_outfits_names.txt'))) { Say '  kept plugins\saved_outfits_names.txt (the names you typed), in case you come back' }
}

function Run([string]$Dir, [bool]$Remove) {
    if (Test-GameRunning $Dir) { Say 'The game is running from this folder. Close it first, then run the installer again.' 'Red'; return $false }
    if ($Remove -and -not $Yes) {
        Say 'WARNING: without the mod, the game drops saved outfits number 11 and up the next time it saves.' 'Yellow'
        Say 'Back up your save first if you want to keep them.' 'Yellow'
        if ((Read-Host 'Type YES to remove the mod').Trim() -ine 'YES') { Say 'Nothing removed.'; return $false }
    }
    if ($Remove) { Uninstall-From $Dir; Say 'More Saved Outfits and Rename removed.' 'Green'; return $true }
    $vise = Get-ViseState $Dir
    if ($vise -ne 'VISE ready') {
        Say "Cannot install here: $vise." 'Red'
        Say 'Install VISE (its whole package) into this folder first, then run this installer again.' 'Yellow'
        return $false
    }
    Install-To $Dir
    Say 'More Saved Outfits and Rename installed. Set the number in plugins\saved_outfits.txt (default 20), then start the game.' 'Green'
    return $true
}

# ------------------------------------------------------------------ main
Say ''
Say 'More Saved Outfits and Rename installer (GTA VI v1.0.2.1, needs VISE)' 'Cyan'
Say '-----------------------------------------------------' 'Cyan'

if ($Target) {
    $ok = Run ([IO.Path]::GetFullPath($Target).TrimEnd('\')) $Uninstall.IsPresent
    if (-not $ok) { exit 1 } else { exit 0 }
}

Say 'Looking for LMB / VODKA installs...'
Find-Installs
$list = @($script:Found.Values)
for (;;) {
    Say ''
    if ($list.Count -eq 0) { Say 'No install found automatically.' 'Yellow' }
    for ($i = 0; $i -lt $list.Count; $i++) {
        $c = $list[$i]; $state = Get-ViseState $c.Dir
        $inst = if (Test-Installed $c.Dir) { ', More Saved Outfits and Rename installed' } else { '' }
        $color = if ($state -eq 'VISE ready') { 'White' } else { 'DarkGray' }
        Say ("  [{0}] {1,-6} {2}  ({3}{4})" -f ($i + 1), $c.Kind, $c.Dir, $state, $inst) $color
    }
    Say '  [B] Browse for the folder myself (the folder with vodka.exe, or LMB''s bin folder)'
    Say '  [Q] Quit'
    $a = (Read-Host 'Choose').Trim()
    if ($a -match '^[Qq]$') { exit 0 }
    $dir = $null
    if ($a -match '^[Bb]$') {
        Add-Type -AssemblyName System.Windows.Forms
        $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
        $dlg.Description = 'Select the folder that contains vise_core.dll (VODKA: the vodka.exe folder; LMB: the bin folder)'
        if ($dlg.ShowDialog() -eq 'OK') { $dir = $dlg.SelectedPath }
    } elseif ($a -match '^\d+$' -and [int]$a -ge 1 -and [int]$a -le $list.Count) {
        $dir = $list[[int]$a - 1].Dir
    }
    if (-not $dir) { continue }
    if ((Split-Path -Leaf $dir) -ine 'bin' -and [IO.File]::Exists((Join-Path $dir 'bin\vise_core.dll'))) { $dir = Join-Path $dir 'bin' }
    $remove = $false
    if (Test-Installed $dir) {
        $b = (Read-Host "More Saved Outfits and Rename is already in $dir. [U]pdate, [R]emove or [C]ancel?").Trim()
        if ($b -match '^[Rr]$') { $remove = $true } elseif ($b -notmatch '^[Uu]$') { continue }
    }
    Say ''
    [void](Run $dir $remove)
    Say ''
    [void](Read-Host 'Press Enter to close')
    exit 0
}
