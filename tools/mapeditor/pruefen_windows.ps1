<#
  Copyright (C) 2026 GZH Neo
  Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
  (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.

  Check of the new map editor under Windows,
  result in ONE report file (Markdown) for the cloud session that has no Windows.

  Procedure (every step continues even if an earlier one fails):
    1. State: branch, commit, uncommitted changes, tools
    2. Build: MapEditorModel, MapTool, MapEditorTests in debug and release (MSVC /W4 /WX);
       if the build folder is missing, it is created with the preset x64-debug
    3. ctest -R MapEditorTests (debug and release)
    4. Find maps: loose maps in the asset folders and in the user folder of both games, plus all
       maps from the .big archives (read only, copies under render-out)
    5. MapTool check over all maps found: read, write, compare (release)
    6. MapTool info for one map per source (sample for the report)

  Call (in the repo folder):
    tools\mapeditor\pruefen_windows.cmd
    powershell -ExecutionPolicy Bypass -File tools\mapeditor\pruefen_windows.ps1
    powershell -ExecutionPolicy Bypass -File tools\mapeditor\pruefen_windows.ps1 -OhneBau
    powershell -ExecutionPolicy Bypass -File tools\mapeditor\pruefen_windows.ps1 -Karten D:\meine\karten

  Starts no game and no window. The EA installation and the asset folders are only read.
  The build folder is shared (default build-x64): do not build in the same folder at the same time
  as another session.
#>
param(
	[string]$BuildDir = "build-x64",
	[switch]$OhneBau,                 # take existing programs (the report notes that)
	[string[]]$Karten = @(),          # further folders with .map or .big
	[string]$Generals = "",           # asset folder Generals (default: from CMakeCache.txt)
	[string]$ZeroHour = "",           # asset folder Zero Hour (default: from CMakeCache.txt)
	[string]$CMake = "",
	[string]$Python = "python",
	[string]$Bericht = ""
)

$ErrorActionPreference = "Continue"
# PowerShell variable names ignore case: $zeilen in a loop is the same variable as $Zeilen.
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
Set-Location $Root
$Start = Get-Date
$Stempel = $Start.ToString("yyyy-MM-dd_HHmmss")
$Out = Join-Path $Root "render-out\mapeditor\$Stempel"
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if ($Bericht -eq "") { $Bericht = Join-Path $Root "render-out\mapeditor\bericht_mapeditor_$Stempel.md" }
$Build = Join-Path $Root $BuildDir

$script:BerichtZeilen = New-Object System.Collections.Generic.List[string]
$script:Uebersicht = New-Object System.Collections.Generic.List[string]
$script:Fehler = 0

function Schreibe([string]$t) { $script:BerichtZeilen.Add($t) }
function Ergebnis([string]$schritt, [bool]$ok, [string]$kurz) {
	$z = if ($ok) { "OK" } else { "ERROR" }
	if (-not $ok) { $script:Fehler++ }
	$script:Uebersicht.Add("| $schritt | $z | $kurz |")
	Write-Host ("[{0}] {1}: {2}" -f $z, $schritt, $kurz)
}
function Block([string]$titel, $inhalt, [int]$max = 80) {
	$liste = @($inhalt)
	Schreibe ""
	Schreibe "<details><summary>$titel</summary>"
	Schreibe ""
	Schreibe '```'
	if ($liste.Count -gt $max) {
		foreach ($z in $liste[0..($max - 1)]) { Schreibe ([string]$z) }
		Schreibe "... ($($liste.Count - $max) more lines, complete in $Out)"
	} else {
		foreach ($z in $liste) { Schreibe ([string]$z) }
	}
	Schreibe '```'
	Schreibe "</details>"
}
function Lauf([string]$name, [string]$exe, [string[]]$argumente) {
	$log = Join-Path $Out "$name.log"
	& $exe @argumente *> $log
	return @{ rc = $LASTEXITCODE; log = $log }
}
function CacheWert([string]$name) {
	$cache = Join-Path $Build "CMakeCache.txt"
	if (-not (Test-Path $cache)) { return "" }
	$z = Select-String -Path $cache -Pattern "^$name`:[A-Z]+=(.*)$" | Select-Object -First 1
	if ($z) { return $z.Matches[0].Groups[1].Value.Trim() }
	return ""
}

# ----------------------------------------------------------------------------------------------
# Tools
if ($CMake -eq "") {
	$c = Get-Command cmake -ErrorAction SilentlyContinue
	if ($c) { $CMake = $c.Source }
	else { $CMake = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" }
}
$CTest = Join-Path (Split-Path $CMake) "ctest.exe"

# ----------------------------------------------------------------------------------------------
# 1. Stand
Schreibe "## Stand"
Schreibe ""
Schreibe "- Branch: ``$((git rev-parse --abbrev-ref HEAD) 2>$null)``"
Schreibe "- Commit: ``$((git log -1 --format='%h %s') 2>$null)``"
$offen = @(git status --porcelain 2>$null)
Schreibe "- Uncommitted changes: $($offen.Count)"
Schreibe "- Build folder: ``$BuildDir``"
Schreibe "- CMake: $CMake ($((& $CMake --version 2>$null | Select-Object -First 1)))"
Schreibe "- Python: $((& $Python --version 2>&1 | Select-Object -First 1))"
if ($offen.Count -gt 0) { Block "git status" $offen 40 }

# ----------------------------------------------------------------------------------------------
# 2. Bau
Schreibe ""
Schreibe "## Bau"
$bauOk = @{ Debug = $true; Release = $true }
if ($OhneBau) {
	Schreibe ""
	Schreibe "Build skipped (-OhneBau): the existing programs are tested."
} else {
	if (-not (Test-Path (Join-Path $Build "CMakeCache.txt"))) {
		$r = Lauf "configure" $CMake @("--preset", "x64-debug", "-B", $Build)
		Ergebnis "Configure" ($r.rc -eq 0) "Preset x64-debug to $BuildDir, exit $($r.rc)"
		if ($r.rc -ne 0) { Block "Configure (end)" (Get-Content $r.log -Tail 40) }
	} else {
		# Configure again so that the new CMakeLists (MapEditor) are certainly read.
		$r = Lauf "configure" $CMake @("-S", $Root, "-B", $Build)
		Ergebnis "Configure" ($r.rc -eq 0) "$BuildDir, exit $($r.rc)"
		if ($r.rc -ne 0) { Block "Configure (end)" (Get-Content $r.log -Tail 40) }
	}
	foreach ($k in @("Debug", "Release")) {
		$t0 = Get-Date
		$r = Lauf "build_$k" $CMake @("--build", $Build, "--config", $k, "--target", "MapTool", "MapEditorTests", "--", "/m", "/nologo", "/v:minimal")
		$bauOk[$k] = ($r.rc -eq 0)
		$warn = @(Select-String -Path $r.log -Pattern "warning C\d+|warning LNK\d+" | ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique)
		$fehl = @(Select-String -Path $r.log -Pattern "error C\d+|error LNK\d+|fatal error|error MSB" | ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique)
		Ergebnis "Build $k" $bauOk[$k] ("Exit {0}, {1} warnings, {2} errors, {3:N0} s" -f $r.rc, $warn.Count, $fehl.Count, ((Get-Date) - $t0).TotalSeconds)
		if ($fehl.Count -gt 0) { Block "Errors $k" $fehl 60 }
		if ($warn.Count -gt 0) { Block "Warnings $k" $warn 60 }
		if ($r.rc -ne 0 -and $fehl.Count -eq 0) { Block "Bau $k (Ende)" (Get-Content $r.log -Tail 40) }
	}
}

# ----------------------------------------------------------------------------------------------
# 3. ctest
Schreibe ""
Schreibe "## MapEditorTests"
foreach ($k in @("Debug", "Release")) {
	if (-not $bauOk[$k]) { Ergebnis "ctest $k" $false "skipped, build failed"; continue }
	if (-not (Test-Path $CTest)) { Ergebnis "ctest $k" $false "ctest.exe not found next to $CMake"; continue }
	$r = Lauf "ctest_$k" $CTest @("--test-dir", $Build, "-C", $k, "-R", "MapEditorTests", "-V")
	$zeilen = @(Get-Content $r.log)
	$summe = ($zeilen | Select-String -Pattern "checks, \d+ failures" | Select-Object -Last 1)
	$kurz = if ($summe) { $summe.Line.Trim() } else { "no summary line" }
	$ok = ($r.rc -eq 0) -and ($zeilen | Select-String -Pattern "tests passed" -Quiet)
	Ergebnis "ctest $k" $ok "Exit $($r.rc), $kurz"
	if (-not $ok) { Block "ctest $k" $zeilen 120 }
}

# ----------------------------------------------------------------------------------------------
# 4. Find maps
Schreibe ""
Schreibe "## Karten"
Schreibe ""
if ($Generals -eq "") { $Generals = CacheWert "GENERALS_ASSETS_DIR" }
if ($ZeroHour -eq "") { $ZeroHour = CacheWert "GENERALSZH_ASSETS_DIR" }
$dokumente = [Environment]::GetFolderPath("MyDocuments")
$quellen = New-Object System.Collections.Generic.List[object]
function Quelle([string]$name, [string]$pfad) {
	if ($pfad -ne "" -and (Test-Path $pfad)) { $script:quellen.Add(@{ name = $name; pfad = (Resolve-Path $pfad).Path }) }
	Schreibe ("- {0}: ``{1}`` {2}" -f $name, $pfad, $(if ($pfad -ne "" -and (Test-Path $pfad)) { "" } else { "(not present)" }))
}
Quelle "Generals-Assets" $Generals
Quelle "ZeroHour-Assets" $ZeroHour
if ($dokumente -ne "") {
	Quelle "Generals-Benutzerkarten" (Join-Path $dokumente "GZH Neo\Generals\Maps")
	Quelle "ZeroHour-Benutzerkarten" (Join-Path $dokumente "GZH Neo\Zero Hour\Maps")
	# maps of EA's original game, read only
	Quelle "Generals-Benutzerkarten-EA" (Join-Path $dokumente "Command and Conquer Generals Data\Maps")
	Quelle "ZeroHour-Benutzerkarten-EA" (Join-Path $dokumente "Command and Conquer Generals Zero Hour Data\Maps")
}
$i = 0
foreach ($k in $Karten) { $i++; Quelle "Extra$i" $k }

$kartenOrdner = Join-Path $Out "karten"
$pruefListe = New-Object System.Collections.Generic.List[object]
foreach ($q in $quellen) {
	# Check loose maps directly (read only).
	$lose = @(Get-ChildItem -Path $q.pfad -Recurse -Filter *.map -File -ErrorAction SilentlyContinue)
	if ($lose.Count -gt 0) { $pruefListe.Add(@{ name = "$($q.name) (lose)"; pfad = $q.pfad; anzahl = $lose.Count }) }
	# Maps from .big archives into a copy.
	$ziel = Join-Path $kartenOrdner $q.name
	$r = Lauf "big_$($q.name)" $Python @((Join-Path $PSScriptRoot "big_maps.py"), $ziel, $q.pfad)
	$n = @(Get-ChildItem -Path $ziel -Recurse -Filter *.map -File -ErrorAction SilentlyContinue).Count
	if ($n -gt 0) { $pruefListe.Add(@{ name = "$($q.name) (.big)"; pfad = $ziel; anzahl = $n }) }
	if ($r.rc -ne 0) { Block "big_maps $($q.name)" (Get-Content $r.log -Tail 20) }
}
Schreibe ""
Schreibe "| Quelle | Karten |"
Schreibe "|---|---|"
foreach ($p in $pruefListe) { Schreibe "| $($p.name) | $($p.anzahl) |" }
# Sum by hand: Measure-Object -Property does not read hashtable keys in Windows PowerShell 5.1.
$gesamt = 0
foreach ($p in $pruefListe) { $gesamt += [int]$p.anzahl }
Ergebnis "Maps found" ($gesamt -gt 0) "$gesamt maps from $($pruefListe.Count) sources"

# ----------------------------------------------------------------------------------------------
# 5. MapTool check
Schreibe ""
Schreibe "## Rundlauf (MapTool check)"
Schreibe ""
Schreibe "OK = file equal; DATA = chunk data equal, only the packed file differs; UPGR = older"
Schreibe "section versions written in the newest one, content equal after reading back; DIFF = chunk data"
Schreibe "different; FAIL = not readable or not writable."
$konfig = if ($bauOk["Release"]) { "Release" } else { "Debug" }
$mapTool = Get-ChildItem -Path $Build -Recurse -Filter MapTool.exe -File -ErrorAction SilentlyContinue |
	Where-Object { $_.Directory.Name -eq $konfig } | Select-Object -First 1
if (-not $mapTool) {
	Ergebnis "MapTool check" $false "MapTool.exe ($konfig) not found"
} else {
	Schreibe ""
	Schreibe "Programm: ``$($mapTool.FullName)``"
	Schreibe ""
	Schreibe "| Source | Maps | OK | DATA | UPGR | DIFF | FAIL | Warnings | Time |"
	Schreibe "|---|---|---|---|---|---|---|---|---|"
	$status = @("OK", "DATA", "UPGR", "DIFF", "FAIL")
	$auffaellig = New-Object System.Collections.Generic.List[string]
	$hochstufungen = @{}
	$summen = @{ OK = 0; DATA = 0; UPGR = 0; DIFF = 0; FAIL = 0 }
	$j = 0
	foreach ($p in $pruefListe) {
		$j++
		$t0 = Get-Date
		$r = Lauf "check_$j" $mapTool.FullName @("check", $p.pfad)
		$ausgabe = @(Get-Content $r.log)
		$z = @{ OK = 0; DATA = 0; UPGR = 0; DIFF = 0; FAIL = 0 }
		$warn = 0
		$aktuell = ""
		foreach ($l in $ausgabe) {
			$kopfzeile = $false
			foreach ($st in $status) {
				if ($l.StartsWith($st + " ")) { $z[$st]++; $summen[$st]++; $aktuell = $st; $kopfzeile = $true }
			}
			if ($kopfzeile) {
				if ($aktuell -ne "OK" -and $aktuell -ne "UPGR") { $auffaellig.Add("[$($p.name)] $l") }
				continue
			}
			if ($l -match "^\s+warning:") { $warn++ }
			if ($l -match "^\s+upgrade: (.*?)( \(\d+x\))?$") {
				$art = $Matches[1]
				if ($hochstufungen.ContainsKey($art)) { $hochstufungen[$art]++ } else { $hochstufungen[$art] = 1 }
			}
			# Details only for maps that are not OK or upgraded; warnings always.
			if ($l -match "^\s+" -and (($aktuell -ne "OK" -and $aktuell -ne "UPGR") -or $l -match "^\s+warning:")) {
				$auffaellig.Add("    $($l.Trim())")
			}
		}
		Schreibe ("| {0} | {1} | {2} | {3} | {4} | {5} | {6} | {7} | {8:N0} s |" -f $p.name, $p.anzahl, $z.OK, $z.DATA, $z.UPGR, $z.DIFF, $z.FAIL, $warn, ((Get-Date) - $t0).TotalSeconds)
	}
	$ok = ($summen.DIFF -eq 0) -and ($summen.FAIL -eq 0) -and ($gesamt -gt 0)
	Ergebnis "MapTool check" $ok ("{0} OK, {1} DATA, {2} UPGR, {3} DIFF, {4} FAIL" -f $summen.OK, $summen.DATA, $summen.UPGR, $summen.DIFF, $summen.FAIL)
	if ($hochstufungen.Count -gt 0) {
		Schreibe ""
		Schreibe "Upgrades (maps per kind; UPGR means: only such sections differ, content equal after reading back):"
		Schreibe ""
		Schreibe "| Art | Karten |"
		Schreibe "|---|---|"
		foreach ($art in ($hochstufungen.Keys | Sort-Object)) { Schreibe "| $art | $($hochstufungen[$art]) |" }
	}
	if ($auffaellig.Count -gt 0) { Block "DATA, DIFF, FAIL with details; warnings" $auffaellig 400 }

	# ------------------------------------------------------------------------------------------
	# 6. Sample
	Schreibe ""
	Schreibe "## Sample (MapTool info)"
	foreach ($p in $pruefListe) {
		$karte = Get-ChildItem -Path $p.pfad -Recurse -Filter *.map -File -ErrorAction SilentlyContinue | Select-Object -First 1
		if (-not $karte) { continue }
		$r = Lauf "info_$($p.name -replace '[^A-Za-z0-9]', '_')" $mapTool.FullName @("info", $karte.FullName)
		Block "$($p.name): $($karte.Name)" (Get-Content $r.log) 60
	}
}

# ----------------------------------------------------------------------------------------------
# Report
$dauer = "{0:N0} s" -f ((Get-Date) - $Start).TotalSeconds
$kopf = New-Object System.Collections.Generic.List[string]
$kopf.Add("# Test report of the map editor (Windows) $Stempel")
$kopf.Add("")
$kopf.Add("Result: **$(if ($script:Fehler -eq 0) { 'passed' } else { "$($script:Fehler) step(s) with errors" })**, Duration $dauer.")
$kopf.Add("Logs: ``$Out``")
$kopf.Add("")
$kopf.Add("| Step | Result | Short |")
$kopf.Add("|---|---|---|")
foreach ($z in $script:Uebersicht) { $kopf.Add($z) }
$kopf.Add("")
$alles = $kopf + $script:BerichtZeilen
[System.IO.File]::WriteAllLines($Bericht, [string[]]$alles, (New-Object System.Text.UTF8Encoding($false)))
Write-Host ""
Write-Host "Report: $Bericht"
Write-Host "Please copy the content of this file into the session."
if ($script:Fehler -eq 0) { exit 0 } else { exit 1 }
