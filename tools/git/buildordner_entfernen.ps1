# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Delete build folders safely: the exe folders contain junctions to the asset folders;
# "rm -r" or Remove-Item -Recurse follow them and delete the game data.
# Every junction is released individually with "cmd /c rmdir"; if one is left over, the folder is not deleted.
# File count of the asset folders before/after; if an asset folder is missing or counting fails, nothing is
# deleted (without the comparison a loss of the game data would not be noticed).
#
# Call:  powershell -File tools\git\buildordner_entfernen.ps1 build build-asan
#          powershell -File tools\git\buildordner_entfernen.ps1 build -Assets 'D:\a,D:\b'   (under -File as one text)
param(
    [Parameter(Mandatory = $true, Position = 0, ValueFromRemainingArguments = $true)][string[]]$Ordner,
    # Only named (-Assets), never positional: otherwise the first folder name ends up here.
    [Parameter(DontShow = $true)][string[]]$Assets = @()
)
. (Join-Path $PSScriptRoot '..\pfade.ps1')
if (-not $Assets) { $Assets = @(@($env:GZH_ASSETS_GENERALS, $env:GZH_ASSETS_ZH) | Where-Object { $_ }) }
# Under "powershell -File" a list arrives as one single text: split at commas.
$Assets = @($Assets | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().Trim("'", '"') } | Where-Object { $_ })
$ErrorActionPreference = 'Continue'
if (-not $Assets) { 'WARNING: no asset folders for the comparison (-Assets or GZH_ASSETS_GENERALS/GZH_ASSETS_ZH)' }

# File count per asset folder; $null if the folder is missing or not completely readable.
function Zaehle-Assets {
    $e = @{}
    foreach ($a in $Assets) {
        if (-not (Test-Path -LiteralPath $a -PathType Container)) { $e[$a] = $null; continue }
        $fehler = $null
        $anzahl = (Get-ChildItem -LiteralPath $a -Recurse -File -Force -ErrorAction SilentlyContinue -ErrorVariable fehler | Measure-Object).Count
        $e[$a] = if ($fehler) { $null } else { $anzahl }
    }
    return $e
}
$vorher = Zaehle-Assets
foreach ($a in $Assets) { "Assets before {0}: {1} files" -f $a, $vorher[$a] }
$unzaehlbar = @($Assets | Where-Object { $null -eq $vorher[$_] })
if ($unzaehlbar) {
    "ERROR: asset folder missing or cannot be counted, nothing deleted: $($unzaehlbar -join ', ')"
    exit 1
}

foreach ($o in $Ordner) {
    $p = (Resolve-Path $o -ErrorAction SilentlyContinue).Path
    if (-not $p) { "{0}: missing" -f $o; continue }
    if (-not (Test-Path (Join-Path $p 'CMakeCache.txt'))) { "{0}: not a build folder (CMakeCache.txt missing), skipped" -f $o; continue }
    $links = @(Get-ChildItem -Path $p -Recurse -Force -Attributes ReparsePoint -ErrorAction SilentlyContinue |
               Where-Object { $_.PSIsContainer } | Sort-Object { $_.FullName.Length } -Descending)
    foreach ($l in $links) { cmd /c rmdir "$($l.FullName)" | Out-Null }
    $rest = @(Get-ChildItem -Path $p -Recurse -Force -Attributes ReparsePoint -ErrorAction SilentlyContinue)
    if ($rest.Count -ne 0) { "{0}: {1} links left, NOT deleted" -f $o, $rest.Count; $rest | ForEach-Object { '    ' + $_.FullName }; continue }
    cmd /c rmdir /s /q "$p"
    "{0}: {1} links released -> {2}" -f $o, $links.Count, $(if (Test-Path $p) { 'still there (locked?)' } else { 'deleted' })
}

$nachher = Zaehle-Assets
$abweichung = $false
foreach ($a in $Assets) {
    $gleich = $null -ne $nachher[$a] -and $nachher[$a] -eq $vorher[$a]
    if (-not $gleich) { $abweichung = $true }
    "Assets after {0}: {1} files ({2})" -f $a, $nachher[$a], $(if ($gleich) { 'unchanged' } else { 'DEVIATION' })
}
if ($abweichung) { exit 2 }
