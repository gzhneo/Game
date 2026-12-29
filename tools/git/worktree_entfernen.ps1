# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Remove a worktree safely (taken over from a session scratchpad).
#
# The exe folders of the build directories contain junctions to the asset folders. "git worktree remove
# --force" and "rm -r" follow them and delete the game data. Procedure:
#   1. check the branch (-Branch) and rule out open changes
#   2. move the worktree's render-out to render-out\archiv\<branch> in the main directory
#   3. release all junctions individually with "cmd /c rmdir" (does not follow them); if one is left, abort
#   4. git worktree unlock / remove --force
#   5. with -Reste: treat folders under .claude\worktrees that are no longer a registered worktree the same way
# Before and after, the file count of the asset folders is compared.
#
# Call:  powershell -File tools\git\worktree_entfernen.ps1 -Pfad .claude\worktrees\agent-xyz -Branch mein-branch
#          powershell -File tools\git\worktree_entfernen.ps1 -Reste
param(
    [string]$Pfad,
    [string]$Branch,
    [switch]$Reste,
    [string[]]$Assets = @()
)
. (Join-Path $PSScriptRoot '..\pfade.ps1')
if (-not $Assets) { $Assets = @(@($env:GZH_ASSETS_GENERALS, $env:GZH_ASSETS_ZH) | Where-Object { $_ }) }
$ErrorActionPreference = 'Continue'
if (-not $Assets) { 'WARNING: no asset folders for the comparison (-Assets or GZH_ASSETS_GENERALS/GZH_ASSETS_ZH)' }
$repo = (git rev-parse --path-format=absolute --git-common-dir).Trim() -replace '[\\/]\.git$', ''
$wurzel = Join-Path $repo '.claude\worktrees'
$archiv = Join-Path $repo 'render-out\archiv'

function Zaehle-Assets {
    $e = @{}
    foreach ($a in $Assets) { $e[$a] = (Get-ChildItem $a -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object).Count }
    return $e
}
function Loese-Links($p) {
    $links = @(Get-ChildItem -Path $p -Recurse -Force -Attributes ReparsePoint -ErrorAction SilentlyContinue |
               Where-Object { $_.PSIsContainer } | Sort-Object { $_.FullName.Length } -Descending)
    foreach ($l in $links) { cmd /c rmdir "$($l.FullName)" | Out-Null }
    $rest = @(Get-ChildItem -Path $p -Recurse -Force -Attributes ReparsePoint -ErrorAction SilentlyContinue)
    return @($links.Count, $rest)
}

$vorher = Zaehle-Assets
foreach ($a in $Assets) { "Assets before {0}: {1} files" -f $a, $vorher[$a] }

if ($Pfad) {
    $p = (Resolve-Path $Pfad -ErrorAction SilentlyContinue).Path
    if (-not $p) { "{0}: missing" -f $Pfad }
    else {
        $ist = (git -C $p rev-parse --abbrev-ref HEAD).Trim()
        if ($Branch -and $ist -ne $Branch) { "{0}: branch {1} instead of {2}, aborted" -f $p, $ist, $Branch }
        elseif (($offen = @(git -C $p status --porcelain --untracked-files=normal)).Count -ne 0 -or $LASTEXITCODE -ne 0) {
            # New files that were never added would be gone for good.
            "{0}: open changes or new files, aborted" -f $p
            $offen | Select-Object -First 20 | ForEach-Object { '    ' + $_ }
        }
        else {
            $ro = Join-Path $p 'render-out'
            if ((Test-Path $ro) -and (Get-ChildItem $ro -Force | Measure-Object).Count -gt 0) {
                # Branch names like abnahme/nachtrag: one folder, Move-Item does not create parent folders
                $ziel = Join-Path $archiv ($ist -replace '[\\/]', '-')
                if (Test-Path $ziel) { $ziel = $ziel + '-' + (Split-Path $p -Leaf) }
                New-Item -ItemType Directory -Force $archiv | Out-Null
                Move-Item -LiteralPath $ro -Destination $ziel
                "render-out to {0}" -f $ziel
            }
            if ((Test-Path $ro) -and (Get-ChildItem $ro -Force | Measure-Object).Count -gt 0) { "{0}: render-out not moved, worktree NOT removed" -f $p }
            elseif (($r = Loese-Links $p)[1].Count -ne 0) { "{0}: {1} links left, NOT removed" -f $p, $r[1].Count; $r[1] | ForEach-Object { '    ' + $_.FullName } }
            else {
                try { git -C $repo worktree unlock $p 2>$null | Out-Null } catch { }
                git -C $repo worktree remove --force $p
                "{0} ({1}): {2} links released, worktree removed" -f $p, $ist, $r[0]
            }
        }
    }
}

if ($Reste -and (Test-Path $wurzel)) {
    $registriert = @(git -C $repo worktree list --porcelain | Where-Object { $_ -like 'worktree *' } |
                     ForEach-Object { [IO.Path]::GetFullPath($_.Substring(9)).TrimEnd('\', '/').ToLower() })
    foreach ($d in Get-ChildItem $wurzel -Directory -Force) {
        if ($registriert -contains [IO.Path]::GetFullPath($d.FullName).TrimEnd('\', '/').ToLower()) { continue }
        # A folder that still has its .git may be a worktree git no longer lists, with work in it.
        if (Test-Path -LiteralPath (Join-Path $d.FullName '.git')) { "{0}: still has .git, NOT deleted; check it by hand" -f $d.Name; continue }
        $r = Loese-Links $d.FullName
        if ($r[1].Count -ne 0) { "{0}: {1} links left, NOT deleted" -f $d.Name, $r[1].Count; continue }
        $dateien = (Get-ChildItem $d.FullName -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object).Count
        Remove-Item -LiteralPath $d.FullName -Recurse -Force -ErrorAction SilentlyContinue
        "{0}: remainder with {1} files, {2} links released -> {3}" -f $d.Name, $dateien, $r[0], $(if (Test-Path $d.FullName) { 'still there (locked)' } else { 'deleted' })
    }
    git -C $repo worktree prune
}

$nachher = Zaehle-Assets
foreach ($a in $Assets) { "Assets after {0}: {1} files ({2})" -f $a, $nachher[$a], $(if ($nachher[$a] -eq $vorher[$a]) { 'unchanged' } else { 'DEVIATION' }) }
