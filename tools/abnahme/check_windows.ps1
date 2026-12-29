<#
  Copyright (C) 2026 GZH Neo
  Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
  (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.

  Check under Windows in one pass, result in ONE report file (Markdown) that can be
  passed on (e.g. to a cloud session that has no Windows).

  Procedure (every step continues even if an earlier one fails; exception: without a
  successful build no games are started, so that old exes are not tested):
    1. State: branch, commit, uncommitted changes
       Static checks: the checks of tools/gate.sh that need no build and no game data (texts in the code,
       numbers in published files, layers, tables, interface names, logic ID, tool self tests); the word lists
       of texte_im_code.py come once per machine from "python tools\refactor\texte_im_code.py --setup"
    2. Build: build-x64 debug/release, build-x64-tools debug/release (missing folders through the preset)
    3. ctest: without assets (-LE assets) debug/release; with -CtestAssets additionally the four replay tests
          (-L assets, ctest -j4); otherwise the replay pool (4.) covers them, only the long debug replays need -Voll
          On the side as background processes from the start of the script: all EA maps against the limits of the map readers
          (map_limits.py) and all .big archives against the rules of the archive reader (big_check.py),
          plus all window layouts (.wnd) of the archives against the rules of the layout reader (wnd_check.py),
          everything without starting the game. The build of build-x64 and build-x64-tools runs concurrently per configuration.
    4. Replays: all reference sets (runner.py check), both games, debug and release;
          distributed individually, by default seven at once (-ReplayParallel), the longest first
          (long replays -- reference .crc over -DebugReplayMaxZeilen lines -- only in release, with -Voll also in debug)
          (durations of the last run in render-out\pruefung\replay_dauer.json). They keep running while
          steps 5 and 6 and the optional tests run -- the script starts the
          next ones in every pause (runner runs do not count for the queue, start tests write with -multiInstance
          their own log).
    5. Start tests: Generals and Zero Hour (debug) at the same time, 60 frames each in a window, log evaluated
          (assertions, leaks, live D3D11 objects, D3D11 validation layer, DDS not loaded, crash reports)
    6. dropped (WorldBuilder start test; the old WorldBuilder is removed, tag WorldBuilder_Alt_Letzter_Stand)
    optional: -Bildvergleich <Praefix>, -Lecksuche, -Tastatur
    7. Map editor (Qt 6): build preset x64-editor and self-test (tools/mapeditor/bauen_windows.ps1); in the standard run, left out with
          -OhneEditor (the first run builds Qt and can take up to an hour)
  The report starts with the time distribution per section including the wait for the queue.

  Call (in the repo folder, PowerShell):
    powershell -ExecutionPolicy Bypass -File tools\abnahme\check_windows.ps1
    powershell -ExecutionPolicy Bypass -File tools\abnahme\check_windows.ps1 -Schnell
    powershell -ExecutionPolicy Bypass -File tools\abnahme\check_windows.ps1 -Bildvergleich x64ref -Lecksuche

  Rules: games only in a window (-win), before every start the queue
  (tools/abnahme/slot.py, wait_free), the user's Options.ini stays untouched, no foreign
  processes are terminated. The EA installation is not touched.
#>
param(
	[switch]$Schnell,                 # only state, build and ctest without assets
	[switch]$OhneBau,                 # take existing exes (the report notes that)
	[switch]$Neubau,                  # --clean-first: recompile everything, then the report shows all warnings
	[switch]$WorldBuilder,            # no effect (the old WorldBuilder is removed), stays for old calls
	[switch]$OhneWorldBuilder,        # no effect, stays for old calls
	[switch]$CtestAssets,             # zusaetzlich ctest -L assets (die vier Replay-Tests, ctest -j4)
	[string]$Bildvergleich = "",      # reference prefix under render-out, e.g. x64ref
	[switch]$Lecksuche,               # tools/lecksuche/lecksuche.py --auswahl abnahme (needs build-leak)
	[switch]$Tastatur,                # tools/abnahme/tastatur_test.py (menu and game)
	[switch]$Editor,                  # build the map editor (preset x64-editor, Qt 6) and self-test (tools/mapeditor/bauen_windows.ps1); runs in the standard run
	[switch]$OhneEditor,              # leave out the map editor (the first run builds Qt and takes up to an hour)
	[string]$CMake = "",
	[string]$Python = "python",
	[int]$ReplayTimeout = 5400,
	[int]$ReplayParallel = 7,         # simultaneous replays (-runner, one core each); 1 for timing measurements
	[switch]$Voll,                    # also the long replays in the debug build (otherwise release only)
	[int]$DebugReplayMaxZeilen = 1000, # longer reference .crc count as long and only run in release
	[int]$StartTimeout = 600,         # seconds per start test, then the game itself is terminated
	[string]$Bericht = "",
	[string]$Benutzerdaten = ""       # own user folder of the test runs (subfolders Generals and ZeroHour), e.g. for another language
)

$ErrorActionPreference = "Continue"
# Note: PowerShell variable names are case-insensitive ($Zeilen and $zeilen are the same variable).
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
Set-Location $Root
. (Join-Path $PSScriptRoot '..\pfade.ps1')
$Start = Get-Date
$Stempel = $Start.ToString("yyyy-MM-dd_HHmmss")
$Out = Join-Path $Root "render-out\pruefung\$Stempel"
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if ($Bericht -eq "") { $Bericht = Join-Path $Root "render-out\pruefung\pruefbericht_$Stempel.md" }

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
	Schreibe ""
	Schreibe "<details><summary>$titel</summary>"
	Schreibe ""
	Schreibe '```'
	$liste = @($inhalt)
	if ($liste.Count -gt $max) {
		foreach ($z in $liste[0..($max - 1)]) { Schreibe ([string]$z) }
		Schreibe "... ($($liste.Count - $max) more lines, complete in $Out)"
	} else {
		foreach ($z in $liste) { Schreibe ([string]$z) }
	}
	Schreibe '```'
	Schreibe "</details>"
}
function Dauer([datetime]$t0) { "{0:N0} s" -f ((Get-Date) - $t0).TotalSeconds }

# Run a command, output to a file, exit code back
function Lauf([string]$name, [string]$exe, [string[]]$argumente, [string]$ordner = $Root) {
	$log = Join-Path $Out "$name.log"
	$alt = Get-Location
	Set-Location $ordner
	& $exe @argumente *> $log
	$rc = $LASTEXITCODE
	Set-Location $alt
	return @{ rc = $rc; log = $log }
}

function WarteAufSlot([int]$parallel = 1) {
	$t = Get-Date
	& $Python -c "import sys; sys.path.insert(0, r'$Root\tools\abnahme'); from slot import wait_free; wait_free(parallel=$parallel)" | Out-Null
	$script:SlotWarten += ((Get-Date) - $t).TotalSeconds
}

# Replays run beside the other tests: ReplayPump starts the next ones and collects finished ones. It is
# called wherever the script waits (start tests, optional tests), no background job
# (Start-Process inside a PowerShell 5.1 job started nothing).
$script:ReplayJobs = @()
$script:ReplayNext = 0
function ReplayPump() {
	$laufend = 0
	for ($k = 0; $k -lt $script:ReplayNext; $k++) {
		$j = $script:ReplayJobs[$k]
		if ($null -ne $j.rc) { continue }
		if ($j.p.HasExited) {
			$j.rc = $j.p.ExitCode; if ($null -eq $j.rc) { $j.rc = -1 }
			$j.sek = ((Get-Date) - $j.t0).TotalSeconds
		} else { $laufend++ }
	}
	while ($script:ReplayNext -lt $script:ReplayJobs.Count -and $laufend -lt [Math]::Max(1, $ReplayParallel)) {
		$j = $script:ReplayJobs[$script:ReplayNext]
		$script:ReplayNext++
		$argumente = @("tools\determinism\runner.py", "check", "--exe", $j.exe, "--replay", $j.rep,
			"--timeout", "$ReplayTimeout", "--extra", "-ignoreAsserts") + (BenutzerArgs $j.exe) | ForEach-Object { '"' + $_ + '"' }
		$j.t0 = Get-Date
		$j.p = Start-Process -FilePath $Python -ArgumentList $argumente -WorkingDirectory $Root -NoNewWindow -PassThru `
			-RedirectStandardOutput $j.log -RedirectStandardError ($j.log + ".err")
		if ($null -eq $j.p) { $j.rc = -1; continue }   # could not start
		$null = $j.p.Handle   # keeps the exit code available under PowerShell 5.1
		$laufend++
	}
}
# -userData <folder>\<game> for every game start if -userData is set (without spaces in the
# subfolder, because Start-Process under PowerShell 5.1 does not put arguments in quotes)
function BenutzerArgs([string]$exe) {
	if (-not $Benutzerdaten) { return @() }
	$spiel = if ((Split-Path $exe -Leaf) -match "ZH\.exe$") { "ZeroHour" } else { "Generals" }
	return @("-userData", (Join-Path $Benutzerdaten $spiel))
}
function ReplaysOffen() { @($script:ReplayJobs | Where-Object { $null -eq $_.rc }).Count }

# Like Lauf, but keeps the replays going while it waits.
function LaufNebenbei([string]$name, [string]$exe, [string[]]$argumente, [string]$ordner = $Root) {
	$log = Join-Path $Out "$name.log"
	$quoted = $argumente | ForEach-Object { '"' + $_ + '"' }
	$p = Start-Process -FilePath $exe -ArgumentList $quoted -WorkingDirectory $ordner -NoNewWindow -PassThru `
		-RedirectStandardOutput $log -RedirectStandardError ($log + ".err")
	if ($null -eq $p) { return @{ rc = -1; log = $log } }
	$null = $p.Handle
	while (-not $p.WaitForExit(2000)) { ReplayPump }
	$rc = $p.ExitCode
	if (Test-Path ($log + ".err")) { Get-Content ($log + ".err") | Add-Content $log }
	return @{ rc = $rc; log = $log }
}

# Background process (checks without a game window, builds): started now, collected later. Output and
# error stream go to <name>.log(.err); HintergrundEnde waits (keeping the replays going) and merges both.
function Hintergrund([string]$name, [string]$exe, [string[]]$argumente, [string]$ordner = $Root) {
	$log = Join-Path $Out "$name.log"
	$quoted = $argumente | ForEach-Object { '"' + $_ + '"' }
	$p = Start-Process -FilePath $exe -ArgumentList $quoted -WorkingDirectory $ordner -NoNewWindow -PassThru `
		-RedirectStandardOutput $log -RedirectStandardError ($log + ".err")
	if ($null -ne $p) { $null = $p.Handle }
	return @{ p = $p; log = $log; t0 = Get-Date }
}
function HintergrundEnde($h) {
	if ($null -eq $h.p) { return @{ rc = -1; log = $h.log; sek = 0.0 } }
	while (-not $h.p.WaitForExit(2000)) { ReplayPump }
	$rc = $h.p.ExitCode
	if (Test-Path ($h.log + ".err")) { Get-Content ($h.log + ".err") | Add-Content $h.log }
	return @{ rc = $rc; log = $h.log; sek = ($h.p.ExitTime - $h.t0).TotalSeconds }
}

# Map and archive checks run beside everything else (they read only the game data).
$script:BgKarten = $null
$script:BgBig = $null
$script:BgWnd = $null
function KartenBigErgebnis() {
	if ($null -ne $script:BgKarten) {
		$r = HintergrundEnde $script:BgKarten
		Schreibe ""
		Schreibe "## Kartengrenzen"
		$summe = (Get-Content $r.log | Select-Object -Last 1)
		Ergebnis "Map limits (all EA maps)" ($r.rc -eq 0) ("{0}, {1:N0} s (on the side)" -f $summe, $r.sek)
		Block "Kartengrenzen" (Get-Content $r.log) 80
		$script:BgKarten = $null
	}
	if ($null -ne $script:BgBig) {
		$r = HintergrundEnde $script:BgBig
		Schreibe ""
		Schreibe "## BIG-Archive"
		$summe = (Get-Content $r.log | Select-Object -Last 1)
		Ergebnis "BIG archives (asset folder)" ($r.rc -eq 0) ("{0}, {1:N0} s (on the side)" -f $summe, $r.sek)
		Block "BIG-Archive" (Get-Content $r.log) 80
		$script:BgBig = $null
	}
	if ($null -ne $script:BgWnd) {
		$r = HintergrundEnde $script:BgWnd
		Schreibe ""
		Schreibe "## Fensterlayouts (.wnd)"
		$summe = (Get-Content $r.log | Select-Object -Last 1)
		Ergebnis "Window layouts (all .wnd of the archives)" ($r.rc -eq 0) ("{0}, {1:N0} s (on the side)" -f $summe, $r.sek)
		Block "Fensterlayouts" (Get-Content $r.log) 80
		$script:BgWnd = $null
	}
}

# Time per section for the report; Phase closes the previous section.
$script:Phasen = @()
$script:PhaseName = ""
$script:PhaseStart = Get-Date
$script:SlotWarten = 0.0
function Phase([string]$name) {
	$jetzt = Get-Date
	if ($script:PhaseName -ne "") { $script:Phasen += , @($script:PhaseName, ($jetzt - $script:PhaseStart).TotalSeconds) }
	$script:PhaseName = $name
	$script:PhaseStart = $jetzt
}

# ----------------------------------------------------------------------------------------------
# find the tools
if ($CMake -eq "") {
	$c = Get-Command cmake -ErrorAction SilentlyContinue
	if ($c) { $CMake = $c.Source }
	else { $CMake = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" }
}
$CTest = Join-Path (Split-Path $CMake) "ctest.exe"

# ----------------------------------------------------------------------------------------------
# 1. Stand
Phase "Stand"
$t0 = Get-Date
$branch = (git rev-parse --abbrev-ref HEAD) 2>$null
$commit = (git log -1 --format="%h %s") 2>$null
$commitVoll = (git rev-parse HEAD) 2>$null
$offen = @(git status --porcelain 2>$null)
Schreibe "## Stand"
Schreibe ""
Schreibe "- Branch: ``$branch``"
Schreibe "- Commit: ``$commit``"
Schreibe "- Uncommitted changes: $($offen.Count)"
Schreibe "- Machine: $env:COMPUTERNAME, $((Get-CimInstance Win32_Processor | Select-Object -First 1).Name)"
Schreibe "- GPU: $((Get-CimInstance Win32_VideoController | Select-Object -First 1).Name)"
Schreibe "- CMake: $CMake"
Schreibe "- Asset copies: GZH_ASSETS_GENERALS=``$env:GZH_ASSETS_GENERALS``, GZH_ASSETS_ZH=``$env:GZH_ASSETS_ZH``"
# Map, archive and layout checks and new build folders take the asset folders from these variables
if (-not ($env:GZH_ASSETS_GENERALS -and $env:GZH_ASSETS_ZH)) {
	Ergebnis "Asset copies (GZH_ASSETS_GENERALS, GZH_ASSETS_ZH)" $false "not set; map, BIG and layout checks run without data"
}
if ($offen.Count -gt 0) { Block "git status" $offen 40 }

# Map files against the reader limits and .big archives against the rules of the archive reader (a rejected
# archive is not loaded at all): needs only the game data, so it runs during the build and the tests.
if (-not $Schnell) {
	$script:BgKarten = Hintergrund "kartengrenzen" $Python @("tools\abnahme\map_limits.py")
	$script:BgBig = Hintergrund "bigpruefung" $Python @("tools\abnahme\big_check.py")
	$script:BgWnd = Hintergrund "wndpruefung" $Python @("tools\abnahme\wnd_check.py")
}

# ----------------------------------------------------------------------------------------------
# Static checks shared with tools/gate.sh: they need neither a build nor game data. Two gate steps are left out
# because the Windows build covers them: the Debug output after a condition (C4390 breaks the Release build with
# /WX) and the GPU_ enumerations (the static_asserts in d3d11device_enums.inl compare every value with the SDK).
# The word lists of texte_im_code.py come once per machine from "python tools\refactor\texte_im_code.py --setup".
Phase "Static checks"
Schreibe ""
Schreibe "## Static checks"
$replayDateien = @(Get-ChildItem (Join-Path $Root "tests\replays") -Recurse -Filter *.rep | Sort-Object FullName | ForEach-Object { $_.FullName })
$statisch = @(
	@{ n = "Code texts English, no markers"; a = @("tools\refactor\texte_im_code.py") },
	@{ n = "No TODO, finding or plan numbers in published files"; a = @("tools\refactor\nummern_im_text.py") },
	@{ n = "Published tools, tests and data in English"; a = @("tools\refactor\englisch_im_werkzeug.py") },
	@{ n = "Replay command tool reads the reference replays"; a = @("tools\fuzz\replaycmd\replaycmd.py", "selftest") + $replayDateien },
	@{ n = "INI tables with end entry"; a = @("tools\refactor\tabellenende.py") },
	@{ n = "Shader slot table"; a = @("tools\render\plaetze_pruefen.py") },
	@{ n = "Renderer layers"; a = @("tools\refactor\renderer_schichten.py") },
	@{ n = "Project texts (Data/Text)"; a = @("tools\refactor\projekttexte.py") },
	@{ n = "Interface names: inventory matches the code"; a = @("tools\inhalt\schnittstellen.py", "--pruefen") },
	@{ n = "The game logic calls its own math functions"; a = @("tools\determinism\mathcheck.py") },
	@{ n = "Logic ID matches the reference replays"; a = @("tools\determinism\logikkennung.py", "--pruefen") },
	@{ n = "Editors and Babylon: every text translated"; a = @("tools\mapeditor\lang_check.py") },
	@{ n = "Layers under Code/"; a = @("tools\schichten\pruefen.py") },
	@{ n = "Game folders hold only their three files"; a = @("tools\mdsync\treediff.py", "--overlap") },
	@{ n = "Texture tier tool, self test"; a = @("tools\assets\build_texture_tiers.py", "--selftest") },
	@{ n = "AI texture set tool, self test"; a = @("tools\assets\ki_satz.py", "--selftest") },
	@{ n = "Tier metrics tool, self test"; a = @("tools\assets\stufen_kennzahlen.py", "--selftest") },
	@{ n = "Texture package tool, self test"; a = @("tools\assets\build_texture_package.py", "--selftest") }
)
foreach ($s in $statisch) {
	$t = Get-Date
	$r = Lauf ("static_" + [IO.Path]::GetFileNameWithoutExtension($s.a[0])) $Python $s.a
	$letzte = (Get-Content $r.log | Where-Object { $_.Trim() } | Select-Object -Last 1)
	Ergebnis $s.n ($r.rc -eq 0) "$letzte, $(Dauer $t)"
	if ($r.rc -ne 0) { Block $s.n (Get-Content $r.log -Tail 40) 40 }
}
# The replay command numbers come from MessageStream.h; one fixed entry shows the table was read.
$r = Lauf "static_replaycmd_types" $Python @("tools\fuzz\replaycmd\replaycmd.py", "types")
$typOk = ($r.rc -eq 0) -and [bool](Select-String -Path $r.log -Pattern '^1092 MSG_SET_REPLAY_CAMERA$' -CaseSensitive)
Ergebnis "Replay command numbers from MessageStream.h" $typOk "Exit $($r.rc), 1092 MSG_SET_REPLAY_CAMERA $(if ($typOk) { 'found' } else { 'missing' })"

# ----------------------------------------------------------------------------------------------
# 2. Bau
Phase "Bau"
Schreibe ""
Schreibe "## Bau"
$bauOk = $true
if ($OhneBau) {
	Schreibe ""
	Schreibe "Build skipped (-OhneBau): the existing exes are tested."
} else {
	$ziele = @(
		@{ ordner = "build-x64"; preset = "x64-debug"; konfig = @("Debug", "Release") },
		@{ ordner = "build-x64-tools"; preset = "x64-tools"; konfig = @("Debug", "Release") }
	)
	foreach ($z in $ziele) {
		$z.ok = $true
		if (-not (Test-Path (Join-Path $Root $z.ordner))) {
			$r = Lauf "configure_$($z.ordner)" $CMake @("--preset", $z.preset)
			Ergebnis "Configure $($z.ordner)" ($r.rc -eq 0) "Preset $($z.preset), exit $($r.rc)"
			if ($r.rc -ne 0) { $bauOk = $false; $z.ok = $false; Block "configure $($z.ordner)" (Get-Content $r.log -Tail 40) }
		}
	}
	# Per configuration both trees build at the same time (they share no files, msbuild -m spreads each over
	# the cores); Debug first, then Release.
	foreach ($k in @("Debug", "Release")) {
		$laeufe = @()
		foreach ($z in $ziele) {
			if (-not $z.ok) { continue }
			$bauArgs = @("--build", $z.ordner, "--config", $k)
			if ($Neubau) { $bauArgs += "--clean-first" }
			$laeufe += , @{ z = $z; h = (Hintergrund "build_$($z.ordner)_$k" $CMake ($bauArgs + @("--", "-m"))) }
		}
		foreach ($l in $laeufe) {
			$z = $l.z
			$r = HintergrundEnde $l.h
			$fehlerZeilen = @(Select-String -Path $r.log -Pattern " error |error LNK|fatal error" | ForEach-Object { $_.Line.Trim() } | Select-Object -Unique)
			# MSBuild repeats a header warning once per project; drop the "[x.vcxproj]" suffix before counting
			$warnungen = @(Select-String -Path $r.log -Pattern ": warning " | ForEach-Object {
				($_.Line -replace '\s*\[[^\]]*\.vcxproj\]\s*$', '' -replace '^\s*\d+>', '' -replace [regex]::Escape("$Root\"), '').Trim()
			} | Sort-Object -Unique)
			$ok = ($r.rc -eq 0)
			if (-not $ok) { $bauOk = $false }
			$warnHinweis = if ($Neubau) { "" } else { " (only recompiled files; all with -Neubau)" }
			Ergebnis "Build $($z.ordner) $k" $ok ("Exit $($r.rc), $($fehlerZeilen.Count) errors, $($warnungen.Count) warnings$warnHinweis, {0:N0} s" -f $r.sek)
			if ($fehlerZeilen.Count -gt 0) { Block "Errors $($z.ordner) $k" $fehlerZeilen 60 }
			if ($warnungen.Count -gt 0) {
				$warnungen | Set-Content (Join-Path $Out "warnungen_$($z.ordner)_$k.txt")
				$nachNummer = @($warnungen | ForEach-Object { if ($_ -match 'warning (\w+\d+)') { $Matches[1] } else { "?" } } |
					Group-Object | Sort-Object Count -Descending | ForEach-Object { "{0,6}  {1}" -f $_.Count, $_.Name })
				$nachDatei = @($warnungen | ForEach-Object { if ($_ -match '^(.+?)\(\d+') { $Matches[1] } else { "?" } } |
					Group-Object | Sort-Object Count -Descending | ForEach-Object { "{0,6}  {1}" -f $_.Count, $_.Name })
				Block "Warnings $($z.ordner) $k by number" $nachNummer 200
				Block "Warnings $($z.ordner) $k by file" $nachDatei 150
				# Full list once (Debug), so warnings can be worked off without the log files
				if ($k -eq "Debug") { Block "Warnings $($z.ordner) $k (all)" $warnungen 4000 }
			}
		}
	}
}

# ----------------------------------------------------------------------------------------------
# 3. ctest
Phase "ctest"
Schreibe ""
Schreibe "## ctest"
$ctestLaeufe = @(@{ k = "Debug"; l = @("-LE", "assets") }, @{ k = "Release"; l = @("-LE", "assets") })
# The four asset tests are replays; the replay pool below covers them (only the long Debug replays need -Voll).
# With -CtestAssets they also run through ctest, the four side by side.
if ($CtestAssets -and -not $Schnell) { $ctestLaeufe += @{ k = "Debug"; l = @("-L", "assets", "-j", "4") } }
foreach ($c in $ctestLaeufe) {
	$t = Get-Date
	$name = "ctest_$($c.k)_$($c.l[0].TrimStart('-'))"
	$r = Lauf $name $CTest (@("--test-dir", "build-x64", "-C", $c.k, "--output-on-failure") + $c.l)
	$summe = (Select-String -Path $r.log -Pattern "tests passed" | Select-Object -Last 1).Line
	Ergebnis "ctest $($c.k) $($c.l -join ' ')" ($r.rc -eq 0) "$summe, $(Dauer $t)"
	if ($r.rc -ne 0) { Block "ctest $($c.k) $($c.l -join ' ') (output)" (Get-Content $r.log -Tail 120) 120 }
}

if ($Schnell -or -not $bauOk) {
	KartenBigErgebnis
	if (-not $bauOk) {
		Schreibe ""
		Schreibe "**Aborted before the game tests: the build failed.**"
	}
} else {
	$ExeG = "build-x64\Generals\Code\Main\Debug\GZHNeo.exe"
	$ExeZ = "build-x64\GeneralsMD\Code\Main\Debug\GZHNeoZH.exe"
	$ExeGR = "build-x64\Generals\Code\Main\Release\GZHNeo.exe"
	$ExeZR = "build-x64\GeneralsMD\Code\Main\Release\GZHNeoZH.exe"

	# New crash reports count as errors; remember the state beforehand
	$crashOrdner = @((Split-Path $ExeG), (Split-Path $ExeZ), (Split-Path $ExeGR), (Split-Path $ExeZR)) | ForEach-Object { Join-Path $Root "$_\Crashes" }
	$crashVorher = @{}
	foreach ($d in $crashOrdner) { $crashVorher[$d] = @(if (Test-Path $d) { Get-ChildItem $d -Directory | ForEach-Object Name }) }

	# Warm-up: the first replays of a fresh build all start at once and used to hit the sim thread watchdog;
	# one short start of each exe first (cold start of the graphics stack, shader and file caches) takes a few seconds.
	Phase "Aufwaermstart"
	WarteAufSlot 1
	foreach ($exe in @($ExeG, $ExeZ, $ExeGR, $ExeZR)) {
		$ordner = Join-Path $Root (Split-Path $exe)
		$p = Start-Process -FilePath (Join-Path $ordner (Split-Path $exe -Leaf)) -WorkingDirectory $ordner -PassThru `
			-ArgumentList (@("-win", "-xres", "800", "-yres", "600", "-nologo", "-noaudio", "-fixedTimeStep", "-quitAfter", "5", "-ignoreAsserts", "-multiInstance") + (BenutzerArgs $exe))
		$null = $p.Handle
		if (-not $p.WaitForExit(120000)) { $p.Kill(); $p.WaitForExit() }
	}

	# ------------------------------------------------------------------------------------------
	# 4. Replays: started in the background, reported after the other tests
	Phase "Start replays"
	$saetze = @(
		@($ExeG, "tests\replays\x64"), @($ExeZ, "tests\replays\zh\x64"),
		@($ExeGR, "tests\replays\x64"), @($ExeZR, "tests\replays\zh\x64"),
		@($ExeG, "tests\replays\neueki\x64"), @($ExeZ, "tests\replays\neueki\zh\x64"),
		@($ExeGR, "tests\replays\neueki\x64"), @($ExeZR, "tests\replays\neueki\zh\x64"),
		@($ExeG, "tests\replays\testhilfen\x64"), @($ExeZ, "tests\replays\testhilfen\zh\x64")
	)
	# One job per replay; runner.py uses its own temporary CRC log per run, so runs do not collide.
	# Each -runner instance is single-threaded. Durations are only comparable with -ReplayParallel 1.
	# Plain arrays only: generic List/Queue of hashtables break under PowerShell 5.1 (ArgumentException).
	$jobs = @()
	$uebersprungen = @()
	foreach ($s in $saetze) {
		if (-not (Test-Path $s[1])) { continue }
		$konfig = ($s[0] -split '\\')[4]
		foreach ($rep in (Get-ChildItem $s[1] -Filter *.rep | Sort-Object Name)) {
			$crc = [IO.Path]::ChangeExtension($rep.FullName, ".crc")
			if (-not (Test-Path $crc)) { continue }
			# Debug runs the logic about five times slower; the long replays check the same code in Release.
			if ($konfig -eq "Debug" -and -not $Voll -and @(Get-Content $crc).Count -gt $DebugReplayMaxZeilen) {
				$uebersprungen += "$($rep.Name) ($(Split-Path $s[0] -Leaf) Debug)"
				continue
			}
			$jobs += , @{ exe = $s[0]; satz = $s[1]; konfig = $konfig; rep = $rep.FullName; name = $rep.BaseName; rc = $null; sek = 0.0;
				key = "$($s[0])|$($s[1])\$($rep.Name)";
				log = (Join-Path $Out ("replay_{0}_{1}_{2}_{3}.log" -f (($s[0] -split '\\')[1]), $konfig, ($s[1] -replace '[\\]', '_'), $rep.BaseName)) }
		}
	}
	# Longest first (durations of the last run; unknown ones count as longest): the longest replay
	# alone sets the minimum time, so it must not start last.
	$dauerDatei = Join-Path $Root "render-out\pruefung\replay_dauer.json"
	$alteDauer = @{}
	if (Test-Path $dauerDatei) {
		try { (Get-Content $dauerDatei -Raw | ConvertFrom-Json).PSObject.Properties | ForEach-Object { $alteDauer[$_.Name] = [double]$_.Value } } catch { }
	}
	$jobs = @($jobs | Sort-Object -Descending -Property @{ Expression = { if ($alteDauer.ContainsKey($_.key)) { $alteDauer[$_.key] } else { 1e9 } } })
	$replayStart = Get-Date
	$script:ReplayJobs = $jobs
	$script:ReplayNext = 0
	ReplayPump

	# ------------------------------------------------------------------------------------------
	# 5. Starttests mit Protokollauswertung
	Phase "Starttests"
	Schreibe ""
	Schreibe "## Start tests (debug, 60 frames, window)"
	$muster = [ordered]@{
		"Assertions"               = "ASSERTION FAILURE"
		"Leaks (blocks)"           = "^Leaked a block"
		"Leak total"               = "There were \d+ memory leaks|Leaked a total of"
		"Live D3D11 objects"       = "D3D11-LIVE "
		"D3D11 validation layer"   = "D3D11-Debug-Layer \["
		"DDS not loaded"           = "not loaded"
		"Crash"                    = "EXCEPTION DUMP|^ABORT:|crash report in"
		"Watchdog"                 = "hung for"
		"Test script/camera errors" = "TESTSCRIPT ERROR|CAMERAPATH ERROR"
	}
	# Both games start together: one pass through the queue for two windows; each instance has its own
	# folder and writes its own log (-multiInstance).
	WarteAufSlot 2
	$starts = @()
	foreach ($exe in @($ExeG, $ExeZ)) {
		$ordner = Join-Path $Root (Split-Path $exe)
		$datei = Split-Path $exe -Leaf
		$p = Start-Process -FilePath (Join-Path $ordner $datei) -WorkingDirectory $ordner -PassThru `
			-ArgumentList (@("-win", "-xres", "800", "-yres", "600", "-nologo", "-noaudio", "-fixedTimeStep", "-quitAfter", "60", "-ignoreAsserts", "-multiInstance") + (BenutzerArgs $exe))
		$null = $p.Handle   # otherwise the exit code returns nothing under PowerShell 5.1
		$starts += , @{ ordner = $ordner; datei = $datei; p = $p; t = (Get-Date) }
	}
	$startEnde = (Get-Date).AddSeconds($StartTimeout)
	while ((@($starts | Where-Object { -not $_.p.HasExited }).Count -gt 0) -and ((Get-Date) -le $startEnde)) {
		ReplayPump
		Start-Sleep -Seconds 2
	}
	foreach ($s in $starts) {
		$p = $s.p; $ordner = $s.ordner; $datei = $s.datei; $t = $s.t
		if (-not $p.HasExited) {
			$p.Kill(); $p.WaitForExit()
			$kurz = @("Time limit $StartTimeout s, terminated")
			$ok = $false
		} else {
			$kurz = @("Exit $($p.ExitCode)")
			$ok = ($p.ExitCode -eq 0)
		}
		# -multiInstance: own log m<PID>_DebugLogFileD.txt, as Debug replays in the same folder write DebugLogFileD.txt
		$logDatei = Join-Path $ordner ("m{0}_DebugLogFileD.txt" -f $p.Id)
		if (Test-Path $logDatei) {
			Move-Item $logDatei (Join-Path $Out "start_$datei.DebugLogFileD.txt") -Force
			$logDatei = Join-Path $Out "start_$datei.DebugLogFileD.txt"
			foreach ($k in $muster.Keys) {
				$treffer = @(Select-String -Path $logDatei -Pattern $muster[$k] | ForEach-Object { $_.Line.Trim() })
				if ($treffer.Count -gt 0) {
					$kurz += "$k $($treffer.Count)"
					if ($k -ne "Leak total") { $ok = $false }
					Block "$datei - $k" ($treffer | Select-Object -Unique) 40
				}
			}
		} else {
			$kurz += "no m$($p.Id)_DebugLogFileD.txt"
			$ok = $false
		}
		# further per-instance files (EngineLog) into the report folder, so none pile up next to the exe
		Get-ChildItem $ordner -Filter ("m{0}_*" -f $p.Id) -ErrorAction SilentlyContinue | Move-Item -Destination $Out -Force -ErrorAction SilentlyContinue
		Ergebnis "Start $datei" $ok (($kurz -join ", ") + (", {0:N0} s" -f ($p.ExitTime - $t).TotalSeconds))
	}

	# ------------------------------------------------------------------------------------------
	# optional: image comparison, leak search, keyboard
	Phase "Optional tests"
	if ($Bildvergleich -ne "") {
		Schreibe ""
		Schreibe "## Image comparison against render-out/$Bildvergleich-*"
		# The replays still run beside these runs; -multiInstance lets the picture runs start anyway.
		$faelle = @(
			@("g-shell-d3d11", $ExeG, @("--scene", "shellmap", "--frames", "300,900")),
			@("zh-shell-d3d11", $ExeZ, @("--scene", "shellmap", "--frames", "300,900")),
			@("g-water-d3d11", $ExeG, @("--scene", "skirmish", "--map", "Tournament Lake", "--ai", "2", "--seed", "1", "--frames", "300,900"))
		)
		foreach ($f in $faelle) {
			$t = Get-Date
			WarteAufSlot
			$ziel = "render-out\pruefung\$Stempel\bild_$($f[0])"
			$r = LaufNebenbei "bild_$($f[0])" $Python (@("tools\render\run_render_test.py", "run", "--exe", $f[1], "--out", $ziel,
				"--reference", "render-out\$Bildvergleich-$($f[0])", "--multiInstance") + $f[2] + @("--extra", "-ignoreAsserts"))
			$ab = @(Select-String -Path $r.log -Pattern "^DIFFERS|^ERROR" | ForEach-Object Line)
			Ergebnis "Image $($f[0])" (($r.rc -eq 0) -and ($ab.Count -eq 0)) "$($ab.Count) deviating, exit $($r.rc), $(Dauer $t)"
			if ($ab.Count -gt 0) { Block "Image $($f[0])" $ab 30 }
		}
	}
	if ($Editor -or -not $OhneEditor) {
		Schreibe ""
		Schreibe "## Karteneditor (Preset x64-editor, Qt 6)"
		$t = Get-Date
		# own build folder (build-x64-editor); the replays keep running while it builds and tests
		$r = LaufNebenbei "karteneditor" "powershell.exe" @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "$Root\tools\mapeditor\bauen_windows.ps1", "-Config", "Release")
		$fehl = @(Select-String -Path $r.log -Pattern "^\[ERROR\]" | ForEach-Object Line)
		Ergebnis "Build map editor and self-test (release)" (($r.rc -eq 0) -and ($fehl.Count -eq 0)) "Exit $($r.rc), $($fehl.Count) errors, $(Dauer $t)"
		if ($fehl.Count -gt 0) { Block "Map editor errors" $fehl 30 }
		Block "Map editor (output)" (Get-Content $r.log -Tail 60) 60
	}
	if ($Lecksuche) {
		Schreibe ""
		Schreibe "## Lecksuche"
		# build-leak (call stacks) is a separate folder; an old exe there would not understand the current test scripts
		$t = Get-Date
		$leakOk = $true
		if (-not (Test-Path (Join-Path $Root "build-leak\CMakeCache.txt"))) {
			$r = Lauf "configure_leak" $CMake @("--preset", "x64-debug", "-B", "build-leak", "-DENABLE_MEMORYPOOL_STACKTRACE=ON")
			$leakOk = ($r.rc -eq 0)
			Ergebnis "Configure build-leak" $leakOk "Exit $($r.rc)"
			if (-not $leakOk) { Block "Configure build-leak" (Get-Content $r.log -Tail 40) 40 }
		}
		if ($leakOk) {
			$r = LaufNebenbei "build_leak" $CMake @("--build", "build-leak", "--config", "Debug", "--target", "GZHNeo", "GZHNeoZH", "--", "-m")
			$leakOk = ($r.rc -eq 0)
			Ergebnis "Build build-leak debug" $leakOk "Exit $($r.rc), $(Dauer $t)"
			if (-not $leakOk) { Block "Build build-leak" (Get-Content $r.log -Tail 40) 40 }
		}
	}
	if ($Lecksuche -and $leakOk) {
		$t = Get-Date
		$r = LaufNebenbei "lecksuche" $Python (@("tools\lecksuche\lecksuche.py", "--auswahl", "abnahme", "--out", "render-out\pruefung\$Stempel\lecksuche",
			"--warteschlange", "$Root\tools\abnahme\slot.py") + $(if ($Benutzerdaten) { @("--userData", $Benutzerdaten) } else { @() }))
		Ergebnis "Leak search" ($r.rc -eq 0) "Exit $($r.rc), $(Dauer $t)"
		Block "Lecksuche" (Get-Content $r.log -Tail 60) 60
	}
	if ($Tastatur) {
		Schreibe ""
		Schreibe "## Tastaturtest"
		foreach ($exe in @($ExeG, $ExeZ)) {
			$t = Get-Date
			$r = LaufNebenbei "tastatur_$(Split-Path $exe -Leaf)" $Python @("tools\abnahme\tastatur_test.py", "--exe", $exe, "--out", "render-out\pruefung\$Stempel\tastatur_$(Split-Path $exe -Leaf)")
			Ergebnis "Keyboard $(Split-Path $exe -Leaf)" ($r.rc -eq 0) "Exit $($r.rc), $(Dauer $t)"
			Block "Keyboard $(Split-Path $exe -Leaf)" (Get-Content $r.log -Tail 40) 40
		}
	}

	# ------------------------------------------------------------------------------------------
	# Wait for the replays and report
	Phase "Collect the map and archive checks"
	KartenBigErgebnis
	Phase "Wait for the replays (rest)"
	# Wait visibly: every 30 s the state; runs beyond the replay time limit plus 10 min are given up
	# (runner.py ends its own game after the time limit).
	$warteBis = $replayStart.AddSeconds($ReplayTimeout + 600)
	$naechsteMeldung = Get-Date
	while ((ReplaysOffen) -gt 0) {
		ReplayPump
		if ((Get-Date) -ge $naechsteMeldung) {
			Write-Host ("  Replays: {0} of {1} done, {2} running, {3}" -f ($jobs.Count - (ReplaysOffen)), $jobs.Count,
				($script:ReplayNext - ($jobs.Count - (ReplaysOffen))), (Dauer $replayStart))
			$naechsteMeldung = (Get-Date).AddSeconds(30)
		}
		if ((Get-Date) -gt $warteBis) {
			Write-Host "  Replays: time limit exceeded, open runs count as failed"
			break
		}
		Start-Sleep -Seconds 2
	}
	foreach ($j in $jobs) { if ($null -eq $j.rc) { $j.rc = -1 } }
	Write-Host ("Replays: {0} runs, {1} at the same time, {2}" -f $jobs.Count, $ReplayParallel, (Dauer $replayStart))
	Schreibe ""
	Schreibe "## Replays"
	foreach ($s in $saetze) {
		$meine = @($jobs | Where-Object { $_.exe -eq $s[0] -and $_.satz -eq $s[1] })
		if ($meine.Count -eq 0) { continue }
		$zeilen = @()
		foreach ($j in $meine) {
			$inhalt = @(Get-Content $j.log -ErrorAction SilentlyContinue) + @(Get-Content ($j.log + ".err") -ErrorAction SilentlyContinue)
			$treffer = @($inhalt | Where-Object { $_ -match "OK|ERROR|DEVIATION|Absturzbericht|Traceback|Error" })
			if ($treffer.Count -eq 0) { $treffer = @("$($j.name): no output, exit $($j.rc)") }
			$zeilen += $treffer
		}
		$fehl = @($meine | Where-Object { $_.rc -ne 0 })
		$okN = $meine.Count - $fehl.Count
		Ergebnis "Replays $($s[1]) with $(Split-Path $s[0] -Leaf) ($($meine[0].konfig))" ($fehl.Count -eq 0) "$okN of $($meine.Count) OK"
		Block "Replays $($s[1]) $($s[0])" $zeilen 60
	}
	Schreibe ""
	Schreibe "Replays total: $($jobs.Count) runs, $ReplayParallel at the same time, $(Dauer $replayStart) (in parallel with the start tests)."
	if ($uebersprungen.Count -gt 0) {
		Schreibe ""
		Schreibe "Checked in release only (long, left out in the debug build without -Voll): $($uebersprungen -join ', ')."
	}
	foreach ($j in $jobs) { if ($j.rc -eq 0 -and $j.sek -gt 0) { $alteDauer[$j.key] = [Math]::Round($j.sek, 1) } }
	try { $alteDauer | ConvertTo-Json | Set-Content -Path $dauerDatei -Encoding UTF8 } catch { }

	# Crash reports that arose during the check
	Phase "Abschluss"
	$neu = @()
	foreach ($d in $crashOrdner) {
		if (Test-Path $d) {
			foreach ($n in (Get-ChildItem $d -Directory | ForEach-Object Name)) {
				if ($crashVorher[$d] -notcontains $n) { $neu += (Join-Path $d $n) }
			}
		}
	}
	Ergebnis "Absturzberichte" ($neu.Count -eq 0) "$($neu.Count) neu"
	foreach ($n in $neu) {
		$info = Join-Path $n "Info.txt"
		if (Test-Path $info) { Block "Absturzbericht $n" (Get-Content $info) 40 }
	}
}

# ----------------------------------------------------------------------------------------------
# write the report
$kopf = New-Object System.Collections.Generic.List[string]
$kopf.Add("# Pruefbericht Windows $Stempel")
$kopf.Add("")
$gesamt = if ($script:Fehler -eq 0) { "**passed**" } else { "**$($script:Fehler) step(s) failed**" }
$kopf.Add("State: branch ``$branch``, commit ``$commitVoll``, $($offen.Count) uncommitted changes")
$kopf.Add("")
$kopf.Add("Result: $gesamt, duration $(Dauer $Start). Individual logs: ``$Out``")
$kopf.Add("")
$kopf.Add("| Step | Result | Short |")
$kopf.Add("|---|---|---|")
foreach ($z in $script:Uebersicht) { $kopf.Add($z) }
Phase ""
$kopf.Add("")
$kopf.Add("## Zeitverteilung")
$kopf.Add("")
$kopf.Add("| Section | Duration |")
$kopf.Add("|---|---|")
foreach ($ph in $script:Phasen) { $kopf.Add(("| {0} | {1:N0} s |" -f $ph[0], $ph[1])) }
$kopf.Add(("| of that waiting for the queue (slot.py) | {0:N0} s |" -f $script:SlotWarten))
$alles = @($kopf) + @($script:BerichtZeilen)
[System.IO.File]::WriteAllLines($Bericht, [string[]]$alles, (New-Object System.Text.UTF8Encoding($false)))
Write-Host ""
Write-Host "Report: $Bericht"
if ($script:Fehler -eq 0) { exit 0 } else { exit 1 }
