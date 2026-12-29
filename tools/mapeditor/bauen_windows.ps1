<#
  Copyright (C) 2026 GZH Neo
  Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
  (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.

  Builds the new map editor (MapEditor.exe, Qt 6) under Windows.

  Procedure:
    1. Configure with the preset x64-editor (build folder build-x64-editor). vcpkg builds
       Qt 6 from the manifest feature "editor". The first time that takes long (Qt debug and
       release); afterwards Qt comes from the vcpkg binary cache (%LOCALAPPDATA%\vcpkg\archives) and
       configuring takes only seconds.
    2. Build the target MapEditor (release, with -Config Debug also debug).
    3. Check that the Qt plugins lie next to the exe (platforms\qwindows.dll etc.); if they are
       missing, they are copied from vcpkg.
    4. Self-test: MapEditor.exe --selftest draws all pages in light/dark and German/
       English as PNG to render-out\mapeditor\selbsttest_<time> (without a visible window,
       without touching the user's settings). If the Zero Hour data of the build exists
       (GENERALSZH_ASSETS_DIR), it also starts the engine and saves the 3D view of an
       EA map (map3d_*.png); the map comes from the archives (copy under render-out).

  Parallelism: vcpkg (Qt), MSBuild and the compiler use all logical cores
  ([Environment]::ProcessorCount, so 32 with 16 cores and SMT). Qt needs a lot of memory when compiling,
  roughly 1 to 1.5 GB per job; with little RAM limit it with -Jobs.

  Call (in the repo folder):
    tools\mapeditor\bauen_windows.cmd
    tools\mapeditor\bauen_windows.cmd -Config Debug
    tools\mapeditor\bauen_windows.cmd -Jobs 16 -Starten
    powershell -ExecutionPolicy Bypass -File tools\mapeditor\bauen_windows.ps1 -OhneSelbsttest

  Switches:
    -Config Release|Debug   configuration (default Release)
    -Jobs N                 parallel jobs (default: all logical cores)
    -Neu                    configure anew (cmake --fresh), e.g. after an aborted run
    -OhneSelbsttest         leave out the self-test
    -Ohne3D                 self-test without engine and 3D view
    -Karte <path>           this map for the 3D test (default: Tournament Desert from the archives)
    -Starten                start the editor after the build
    -CMake <path>           cmake.exe (default: from PATH, otherwise VS 2026 Build Tools)
#>
param(
	[ValidateSet("Release", "Debug")]
	[string]$Config = "Release",
	[int]$Jobs = 0,
	[switch]$Neu,
	[switch]$OhneSelbsttest,
	[switch]$Ohne3D,
	[string]$Karte = "",
	[string]$Python = "python",
	[switch]$Starten,
	[string]$CMake = ""
)

$ErrorActionPreference = "Continue"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
Set-Location $Root
$Start = Get-Date
$Stempel = $Start.ToString("yyyy-MM-dd_HHmmss")
$Build = Join-Path $Root "build-x64-editor"
$LogDir = Join-Path $Root "render-out\mapeditor"
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$script:Fehler = 0

function Titel([string]$t) { Write-Host ""; Write-Host "== $t" -ForegroundColor Cyan }
function Gut([string]$t) { Write-Host "[OK] $t" -ForegroundColor Green }
function Schlecht([string]$t) { Write-Host "[ERROR] $t" -ForegroundColor Red; $script:Fehler++ }
function Hinweis([string]$t) { Write-Host "  $t" -ForegroundColor DarkGray }
function Dauer([datetime]$t0) { $d = (Get-Date) - $t0; return ("{0:00}:{1:00}:{2:00}" -f [int][math]::Floor($d.TotalHours), $d.Minutes, $d.Seconds) }
function CacheWert([string]$name) {
	$cache = Join-Path $Build "CMakeCache.txt"
	if (-not (Test-Path $cache)) { return "" }
	$z = Select-String -Path $cache -Pattern "^$name`:[A-Z]+=(.*)$" | Select-Object -First 1
	if ($z) { return $z.Matches[0].Groups[1].Value.Trim() }
	return ""
}

# ----------------------------------------------------------------------------------------------
# Tools and parallelism
if ($CMake -eq "") {
	$c = Get-Command cmake -ErrorAction SilentlyContinue
	if ($c) { $CMake = $c.Source }
	else { $CMake = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" }
}
if (-not (Test-Path $CMake)) {
	Schlecht "cmake not found ($CMake); give it with -CMake"
	exit 1
}

$Kerne = [Environment]::ProcessorCount
if ($Jobs -le 0) { $Jobs = $Kerne }
# vcpkg builds each port with this many jobs (Qt uses Ninja inside vcpkg).
$env:VCPKG_MAX_CONCURRENCY = "$Jobs"
# MSBuild: one shared pool of compiler processes across projects instead of /m times /MP.
$env:UseMultiToolTask = "true"
$env:EnforceProcessCountAcrossBuilds = "true"

# CMake takes RC, CC and CXX from the environment as compiler paths; a leftover value from another
# script (such as RC=0 from a batch file without setlocal) breaks the configure step.
foreach ($name in @("RC", "CC", "CXX")) {
	$wert = [Environment]::GetEnvironmentVariable($name)
	if ($wert -and -not (Test-Path $wert) -and -not (Get-Command $wert -ErrorAction SilentlyContinue)) {
		Write-Host "  Environment variable $name=$wert is not a program and is removed for this run." -ForegroundColor Yellow
		Remove-Item "Env:$name"
	}
}

$ramGB = 0
try { $ramGB = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB) } catch { }

Titel "Karteneditor bauen"
Hinweis "Repo:       $Root"
Hinweis "Build:      $Build ($Config)"
Hinweis "CMake:      $CMake"
Hinweis "Jobs:       $Jobs (logische Kerne: $Kerne, RAM: $ramGB GB)"
if ($ramGB -gt 0 -and $ramGB -lt $Jobs) {
	Write-Host "  Note: little RAM for $Jobs jobs; if the Qt build aborts for lack of memory, restart with -Jobs $([math]::Max(4, $ramGB / 2))." -ForegroundColor Yellow
}

# ----------------------------------------------------------------------------------------------
# 1. Configure (vcpkg builds Qt along the way)
Titel "1. Configure (preset x64-editor, vcpkg feature editor)"
$ersterLauf = -not (Test-Path (Join-Path $Build "vcpkg_installed\x64-windows\share\Qt6\Qt6Config.cmake"))
if ($ersterLauf) {
	Write-Host "  Qt is not installed yet: vcpkg builds it now. With $Jobs jobs roughly 20 to 60 minutes;" -ForegroundColor Yellow
	Write-Host "  if Qt is already in the vcpkg binary cache, it takes a few minutes." -ForegroundColor Yellow
}
$t0 = Get-Date
$confLog = Join-Path $LogDir "bauen_konfigurieren_$Stempel.log"
$confArgs = @("--preset", "x64-editor")
if ($Neu) { $confArgs += "--fresh" }
# ForEach-Object turns stderr records into plain lines (no NativeCommandError decoration).
& $CMake @confArgs 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $confLog
$rc = $LASTEXITCODE
if ($rc -ne 0) {
	Schlecht "Configure, exit $rc, $(Dauer $t0) (log: $confLog)"
	Hinweis "vcpkg errors are usually in build-x64-editor\vcpkg-manifest-install.log and the port logs named there."
	exit 1
}
Gut "Configure, $(Dauer $t0)"

# ----------------------------------------------------------------------------------------------
# 2. Bauen
Titel "2. Bauen (MapEditor, $Config)"
$t0 = Get-Date
$bauLog = Join-Path $LogDir "bauen_$($Config.ToLower())_$Stempel.log"
& $CMake --build $Build --config $Config --target MapEditor --parallel $Jobs -- /nologo /v:minimal 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $bauLog
$rc = $LASTEXITCODE
if ($rc -ne 0) {
	Schlecht "Bau $Config, Exit $rc, $(Dauer $t0) (Log: $bauLog)"
	exit 1
}
$warn = @(Select-String -Path $bauLog -Pattern "warning C\d+|warning LNK\d+" | ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique)
Gut "Build $Config, $($warn.Count) warnings, $(Dauer $t0)"

$exe = Get-ChildItem -Path (Join-Path $Build "Code\Tools\MapEditor") -Recurse -Filter MapEditor.exe -ErrorAction SilentlyContinue |
	Where-Object { $_.Directory.Name -eq $Config } | Select-Object -First 1
if (-not $exe) {
	Schlecht "MapEditor.exe not found under build-x64-editor\Code\Tools\MapEditor\$Config"
	exit 1
}
$ExeDir = $exe.Directory.FullName

# ----------------------------------------------------------------------------------------------
# 3. Qt runtime next to the exe
Titel "3. Qt runtime"
$installed = CacheWert "VCPKG_INSTALLED_DIR"
if ($installed -eq "") { $installed = Join-Path $Build "vcpkg_installed" }
$installed = Join-Path ($installed -replace "/", "\") "x64-windows"
$quelle = if ($Config -eq "Debug") { Join-Path $installed "debug" } else { $installed }

$dllFehlt = -not (Get-ChildItem -Path $ExeDir -Filter "Qt6Core*.dll" -ErrorAction SilentlyContinue)
if ($dllFehlt) {
	# Normally vcpkg's app-local step copies the DLLs; this covers a build without it.
	Copy-Item -Path (Join-Path $quelle "bin\*.dll") -Destination $ExeDir -Force -ErrorAction SilentlyContinue
	Hinweis "DLLs aus $quelle\bin kopiert"
}
$pluginsFehlen = -not (Get-ChildItem -Path (Join-Path $ExeDir "platforms") -Filter "qwindows*.dll" -ErrorAction SilentlyContinue)
if ($pluginsFehlen) {
	$pluginQuelle = Join-Path $quelle "Qt6\plugins"
	foreach ($ordner in @("platforms", "styles", "imageformats", "iconengines")) {
		$von = Join-Path $pluginQuelle $ordner
		if (Test-Path $von) {
			$nach = Join-Path $ExeDir $ordner
			New-Item -ItemType Directory -Force -Path $nach | Out-Null
			Copy-Item -Path (Join-Path $von "*.dll") -Destination $nach -Force
		}
	}
	Hinweis "Qt-Plugins aus $pluginQuelle kopiert"
}
if (-not (Test-Path (Join-Path $ExeDir "MapEditorEngine.dll"))) { Schlecht "MapEditorEngine.dll missing in $ExeDir (3D view)" }
if (-not (Test-Path (Join-Path $ExeDir "Shaders\sm4"))) { Schlecht "Shaders\sm4 missing in $ExeDir (3D view)" }
if (-not (Get-ChildItem -Path $ExeDir -Filter "Qt6Core*.dll" -ErrorAction SilentlyContinue)) { Schlecht "Qt6Core.dll missing in $ExeDir" }
elseif (-not (Get-ChildItem -Path (Join-Path $ExeDir "platforms") -Filter "qwindows*.dll" -ErrorAction SilentlyContinue)) { Schlecht "platforms\qwindows.dll missing in $ExeDir" }
else { Gut "Qt DLLs and plugins lie next to the exe" }

# ----------------------------------------------------------------------------------------------
# 4. Self-test
if (-not $OhneSelbsttest) {
	Titel "4. Self-test"
	$shots = Join-Path $LogDir "selbsttest_$Stempel"
	$t0 = Get-Date
	$argumente = @("--selftest", "`"$shots`"")
	$daten = (CacheWert "GENERALSZH_ASSETS_DIR") -replace "/", "\"
	if (-not $Ohne3D -and $daten -ne "" -and (Test-Path $daten)) {
		if ($Karte -eq "") {
			# A real EA map from the archives, copied once (the archives are only read).
			$kopie = Join-Path $LogDir "karten_zh"
			if (-not (Get-ChildItem -Path $kopie -Recurse -Filter *.map -File -ErrorAction SilentlyContinue | Select-Object -First 1)) {
				& $Python (Join-Path $PSScriptRoot "big_maps.py") $kopie $daten *> (Join-Path $LogDir "karten_zh.log")
			}
			$alle = @(Get-ChildItem -Path $kopie -Recurse -Filter *.map -File -ErrorAction SilentlyContinue)
			$wahl = $alle | Where-Object { $_.Name -like "*Tournament Desert*" } | Select-Object -First 1
			if (-not $wahl) { $wahl = $alle | Select-Object -First 1 }
			if ($wahl) { $Karte = $wahl.FullName }
		}
		if ($Karte -ne "") { $argumente += "`"$Karte`"" }
		$argumente += @("--data", "`"$daten`"")
		Hinweis "3D-Test: Daten $daten"
		if ($Karte -ne "") { Hinweis "3D test: map $Karte" } else { Hinweis "3D test: demo map (no EA map found)" }
	} else {
		Hinweis "3D test skipped (-Ohne3D or no Zero Hour data in GENERALSZH_ASSETS_DIR)"
	}
	# GUI program: Start-Process -Wait, the result comes from its exit code and selftest.log.
	$p = Start-Process -FilePath $exe.FullName -ArgumentList $argumente -WorkingDirectory $ExeDir -Wait -PassThru
	$log = Join-Path $shots "selftest.log"
	if (Test-Path $log) {
		Get-Content $log | Where-Object { $_ -match "^FAIL|^engine:|map3d|images" } | ForEach-Object { Hinweis $_ }
	}
	if ($p.ExitCode -eq 0) { Gut "Self-test, images in $shots, $(Dauer $t0)" }
	else { Schlecht "Self-test, exit $($p.ExitCode) (log: $log)" }
}

# ----------------------------------------------------------------------------------------------
Titel "Ergebnis"
Write-Host "  Editor: $($exe.FullName)"
Write-Host "  Total duration: $(Dauer $Start)"
if ($script:Fehler -eq 0) { Gut "done" } else { Schlecht "$($script:Fehler) errors, see above" }

if ($Starten -and $script:Fehler -eq 0) {
	Start-Process -FilePath $exe.FullName -WorkingDirectory $ExeDir
}
exit $(if ($script:Fehler -eq 0) { 0 } else { 1 })
