<#
  Copyright (C) 2026 GZH Neo
  Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
  (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.

  Hardware test for another machine (Windows 10 or 11, without Python, without a build):
  collects system data and measures the game at several detail levels. Everything in ONE folder that can be
  handed back; the player's settings stay untouched (start switches instead of Options.ini,
  -staticLOD and -quitAfter).

  Procedure:
    1. System data: processor (cores, threads, clock), memory, graphics card (driver, memory),
          Windows version, power plan, screen.
    2. Start test: the game starts in a window, 60 logic frames, log with texture tier, graphics memory,
          worker count and chosen effects.
    3. Per detail level (default Low, Medium) two runs:
          - "echtzeit" (real time): replay of a game at normal speed, 60 seconds, without VSync
              (what the graphics manage without a brake; 30 logic ticks per second remain).
          - "gefecht" (battle): the same battle section with a fixed time step and a camera path (computing load of
              logic and graphics together); time per frame as mean and percentiles.
    4. Worker count: at one detail level (default Low) the same run with fewer job workers than
          the automatic choice (-Arbeiter, default 0,1,3; 0 = serial reference mode). Shows how much
          multithreading brings on this machine, e.g. with 4 cores without SMT.
    5. Effect run (only with -Effekte): at Low the same half battle section, each time with one effect less
          (and without any effects), to see what the graphics cost; replaces parts 3 and 4.
    6. Switch run (only with -Schalter): at Low the same half battle section, each time with one setting of the level
          changed (cloud shadows, light map, particle count, shadow decals, anisotropy, tree sway, soft
          water edges, tank tracks, all together). For this ProjectData\INI\GameLODOverride.ini in the game folder is briefly
          replaced and restored afterwards (also on abort); replaces parts 3 and 4.
    7. Resolution run (only with -Aufloesung): at Low the same half battle section at 1280x720, 1600x900 and
          1920x1080 (window); shows whether the pixel count is the bottleneck; replaces parts 3 and 4.
	7b. Render scale run (only with -Renderskalierung): at Low the same half battle section at 1280x720, 1600x900
	      and 1920x1080, each with the internal render resolution -Anteile (default 1, 0.75, 0.67, 0.5; -renderScale), plus at
	      1920x1080 and the smallest share below 1 the filters bilinear and cas for comparison with bicubic (default). With -gpuTiming:
	      GPU time of the 3D scene, of upscaling and of the whole frame per run (GPUEFFECTS); two images per run
	         (bilder-rs-<run>) for inspection; replaces parts 3 and 4.
    8. Utilization: during every run every 3 s CPU total, CPU of the game (in percent of all logical
          processors) and GPU (3D engine of the game process) through WMI; mean and p95 per run in summary.md
          (the first 15 s of a run do not count). Without counters it shows "-". The query costs some CPU.
    9. summary.md: table of all runs, machine and anomalies.

  Call (PowerShell, in the script's folder; the game folders lie next to it, see -Spielordner):
    powershell -ExecutionPolicy Bypass -File hardwaretest.ps1
    powershell -ExecutionPolicy Bypass -File hardwaretest.ps1 -Spiel generals -Stufen Low,High
    powershell -ExecutionPolicy Bypass -File hardwaretest.ps1 -Schnell        (only start test and real time, about 5 minutes)

  Switches:
    -Spiel zh|generals      which game (default zh)
    -Spielordner <path>     folder with the exe (default: ..\ZeroHour or ..\Generals next to the script folder)
    -Stufen <list>          detail levels (default Low,Medium; High and VeryHigh are not meaningful on weak machines)
    -Breite/-Hoehe          window size (default 1920 x 1080, 1280 x 720 on a smaller screen)
    -Schnell                no battle run (the worker runs then take the real-time run)
    -Aufloesung             only the resolution run (part 7) instead of detail levels and worker count; level from -ArbeiterStufe (default Low)
	-Renderskalierung       only the render scale run (part 7b) instead of detail levels and worker count; level from -ArbeiterStufe
	-Anteile <list>         shares for part 7b (default 1,0.75,0.67,0.5)
    -Schalter               only the switch run (part 6) instead of detail levels and worker count; level from -ArbeiterStufe (default Low)
    -Effekte                only the effect run (part 5) instead of detail levels and worker count; level from -ArbeiterStufe (default Low)
    -Arbeiter <list>        worker counts for part 4 (default 0,1,3; empty = without part 4)
    -ArbeiterStufe <level>  detail level for part 4 (default Low)
    -Ausgabe <folder>       target folder (default: machine name and time under hardwaretest, in the script folder)
#>
[CmdletBinding()]
param(
    [ValidateSet("zh", "generals")][string]$Spiel = "zh",
    [string]$Spielordner,
    [string[]]$Stufen = @("Low", "Medium"),
    [int]$Breite = 0,
    [int]$Hoehe = 0,
    [switch]$Schnell,
    [switch]$Effekte,
    [switch]$Schalter,
    [switch]$Aufloesung,
	[switch]$Renderskalierung,
	[double[]]$Anteile = @(1.0, 0.75, 0.67, 0.5),
    [int[]]$Arbeiter = @(0, 1, 3),
    [string]$ArbeiterStufe = "Low",
    [string]$Ausgabe
)

$ErrorActionPreference = "Stop"
$hier = $PSScriptRoot
$daten = Join-Path $hier "daten"
if (-not $Spielordner) {
    $name = if ($Spiel -eq "zh") { "ZeroHour" } else { "Generals" }
    $Spielordner = Join-Path (Split-Path $hier -Parent) $name
}
$exeName = if ($Spiel -eq "zh") { "GZHNeoZH.exe" } else { "GZHNeo.exe" }
$exe = Join-Path $Spielordner $exeName
if (-not (Test-Path $exe)) { throw "Exe not found: $exe (switch -Spielordner)" }
$replay = Join-Path $daten ($(if ($Spiel -eq "zh") { "zh-tournament-lake.rep" } else { "generals-tournament-lake.rep" }))
$fahrt = Join-Path $daten ($(if ($Spiel -eq "zh") { "gefecht-zh.txt" } else { "gefecht-generals.txt" }))
foreach ($f in @($replay, $fahrt)) { if (-not (Test-Path $f)) { throw "Measurement data missing: $f" } }
$gefechtFrames = if ($Spiel -eq "zh") { 16230 } else { 7230 }

Add-Type -AssemblyName System.Windows.Forms
$schirm = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
if ($Breite -le 0 -or $Hoehe -le 0) {
    if ($schirm.Height -ge 1100) { $Breite = 1920; $Hoehe = 1080 } else { $Breite = 1280; $Hoehe = 720 }
}
if (-not $Ausgabe) { $Ausgabe = Join-Path $hier ("hardwaretest-{0}-{1}" -f $env:COMPUTERNAME, (Get-Date -Format "yyyyMMdd-HHmm")) }
New-Item -ItemType Directory -Force $Ausgabe | Out-Null
$bericht = New-Object System.Collections.Generic.List[string]
function Zeile($t) { $bericht.Add($t); Write-Host $t }

# ---- 1. Systemdaten
$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
$os = Get-CimInstance Win32_OperatingSystem
$ram = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB, 1)
$gpus = Get-CimInstance Win32_VideoController
$plan = (powercfg /getactivescheme) -join " "
$sys = @()
$sys += "Machine: $env:COMPUTERNAME"
$sys += "Prozessor: $($cpu.Name.Trim()), $($cpu.NumberOfCores) Kerne, $($cpu.NumberOfLogicalProcessors) Threads, max. $($cpu.MaxClockSpeed) MHz"
$sys += "Memory: $ram GB"
foreach ($g in $gpus) { $sys += "Graphics: $($g.Name), driver $($g.DriverVersion) ($($g.DriverDate)), memory according to Windows $([math]::Round($g.AdapterRAM / 1MB)) MB" }
$sys += "Windows: $($os.Caption) $($os.Version) (Build $($os.BuildNumber))"
$sys += "Energieplan: $plan"
$sys += "Screen: $($schirm.Width) x $($schirm.Height), measuring window $Breite x $Hoehe"
$sys += "Spiel: $Spiel, $exe"
$sys | Set-Content -Encoding UTF8 (Join-Path $Ausgabe "system.txt")
$sys | ForEach-Object { Write-Host $_ }

# ---- helper functions
$auslastung = New-Object System.Collections.Generic.List[object]
function Probe([int]$id, [string]$prozess, [int]$logisch) {
    $o = @{ cpu = $null; spiel = $null; gpu = $null }
    try { $o.cpu = [double](Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime } catch {}
    try {
        $pp = Get-CimInstance Win32_PerfFormattedData_PerfProc_Process -Filter "IDProcess=$id"
        if ($pp) { $o.spiel = [double]$pp.PercentProcessorTime / $logisch }
    } catch {}
    try {
        $g = Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine |
            Where-Object { $_.Name -like "pid_${id}_*" -and $_.Name -like "*engtype_3D*" }
        if ($g) { $o.gpu = [double](($g | Measure-Object UtilizationPercentage -Sum).Sum) }
    } catch {}
    return $o
}
function Mittel95($werte) {
    $w = @($werte | Where-Object { $null -ne $_ } | Sort-Object)
    if ($w.Count -eq 0) { return @{ m = $null; p95 = $null; n = 0 } }
    $m = ($w | Measure-Object -Average).Average
    $i = [math]::Min($w.Count - 1, [int][math]::Ceiling(0.95 * $w.Count) - 1)
    return @{ m = $m; p95 = $w[$i]; n = $w.Count }
}
function Lauf([string]$kennung, [string[]]$spielArgs, [int]$sekunden) {
    $log = Join-Path $Ausgabe "$kennung.crc"
    Remove-Item $log, "$log.frames.csv", "$log.ticks.csv" -ErrorAction SilentlyContinue
    $alle = @("-win", "-xres", $Breite, "-yres", $Hoehe, "-nologo", "-noaudio", "-ignoreAsserts", "-multiInstance",
              "-crcLog", $log) + $spielArgs
    $start = Get-Date
    $p = Start-Process -FilePath $exe -ArgumentList $alle -WorkingDirectory $Spielordner -PassThru
    $null = $p.Handle   # Windows PowerShell 5.1 only gives ExitCode if the handle was fetched while it ran
    $logisch = [math]::Max(1, [int]$cpu.NumberOfLogicalProcessors)
    $proben = @()
    $abgelaufen = $false
    while (-not $p.WaitForExit(3000)) {
        $t = ((Get-Date) - $start).TotalSeconds
        if ($t -gt $sekunden) { $abgelaufen = $true; break }
        if ($t -gt 15) { $proben += Probe $p.Id "" $logisch }
    }
    $c = Mittel95 ($proben | ForEach-Object { $_.cpu })
    $sp = Mittel95 ($proben | ForEach-Object { $_.spiel })
    $gp = Mittel95 ($proben | ForEach-Object { $_.gpu })
    $auslastung.Add([pscustomobject]@{ lauf = $kennung; cpu = $c; spiel = $sp; gpu = $gp })
    if ($abgelaufen) {
        try { $p.Kill() } catch {}
        return @{ ok = $false; grund = "time limit of $sekunden s exceeded (own process ended)"; log = $log; dauer = ((Get-Date) - $start).TotalSeconds }
    }
    return @{ ok = ($p.ExitCode -eq 0); grund = "Exit $($p.ExitCode)"; log = $log; dauer = ((Get-Date) - $start).TotalSeconds }
}
function Werte([string]$log, [string]$marke) {
    if (-not (Test-Path $log)) { return $null }
    $z = Select-String -Path $log -Pattern "^$marke " -Encoding Default | Select-Object -Last 1
    if (-not $z) { return $null }
    if ($z.Line -match "mean ([\d.]+) p50 ([\d.]+) p95 ([\d.]+) p99 ([\d.]+) max ([\d.]+)") {
        return @{ mean = [double]$Matches[1]; p50 = [double]$Matches[2]; p95 = [double]$Matches[3]; p99 = [double]$Matches[4]; max = [double]$Matches[5] }
    }
    return $null
}
function Info([string]$log, [string]$marke) {
    if (-not (Test-Path $log)) { return "" }
    $z = Select-String -Path $log -Pattern "^$marke " -Encoding Default | Select-Object -First 1
    if ($z) { return $z.Line } else { return "" }
}
function GpuMs([string]$log, [string]$bereich) {
	if (-not (Test-Path $log)) { return $null }
	$z = Select-String -Path $log -Pattern "^GPUEFFECTS " -Encoding Default | Select-Object -Last 1
	if ($z -and $z.Line -match " $bereich ([\d.]+) ms") { return [double]$Matches[1] }
	return $null
}
function Absturz($seit) {
    $d = Join-Path $Spielordner "Crashes"
    if (-not (Test-Path $d)) { return @() }
    return @(Get-ChildItem $d -Directory | Where-Object { $_.LastWriteTime -ge $seit })
}

$seit = Get-Date
$ergebnisse = @()
if ($Effekte -or $Schalter -or $Aufloesung -or $Renderskalierung) { $Stufen = @(); $Arbeiter = @() }

# ---- 2. Starttest
Zeile ""
Zeile "== Starttest"
$r = Lauf "start" @("-quitAfter", "60") 180
Zeile ("Start: {0}, {1:N0} s" -f $r.grund, $r.dauer)
foreach ($m in @("TEXTURETIER", "VIDEOMEM", "WORKERS", "D3D11EFFECTS")) { $i = Info $r.log $m; if ($i) { Zeile $i } }

# ---- 3. Runs per level
foreach ($stufe in $Stufen) {
    Zeile ""
    Zeile "== Level $stufe"
    $echt = Lauf "echtzeit-$stufe" @("-replay", $replay, "-staticLOD", $stufe, "-noVSync", "-quitAfter", "1800") 300
    $e = Werte $echt.log "FRAMES"
    $fx = Info $echt.log "D3D11EFFECTS"
    if ($e) { Zeile ("real time: mean {0:N1} ms (= {1:N0} frames/s), p95 {2:N1} ms, p99 {3:N1} ms, max {4:N0} ms; {5}" -f $e.mean, (1000 / $e.mean), $e.p95, $e.p99, $e.max, $echt.grund) }
    else { Zeile "real time: no measurements ($($echt.grund))" }
    $ge = $null
    if (-not $Schnell) {
        $gef = Lauf "gefecht-$stufe" @("-replay", $replay, "-staticLOD", $stufe, "-fixedTimeStep", "-noVSync", "-cameraPath", $fahrt,
                                       "-shotDir", (Join-Path $Ausgabe "bilder-$stufe"), "-shotEvery", "300", "-quitAfter", "$gefechtFrames") 1800
        $ge = Werte $gef.log "FRAMES"
        if ($ge) { Zeile ("battle: mean {0:N2} ms per frame, p95 {1:N2} ms, p99 {2:N2} ms; {3:N0} s run time; {4}" -f $ge.mean, $ge.p95, $ge.p99, $gef.dauer, $gef.grund) }
        else { Zeile "battle: no measurements ($($gef.grund))" }
    }
    $ergebnisse += [pscustomobject]@{ stufe = $stufe; echt = $e; gefecht = $ge; effekte = $fx }
}

# ---- 4. Arbeiterzahl
$arbeiterErgebnisse = @()
if ($Arbeiter.Count -gt 0) {
    Zeile ""
    Zeile "== Worker count (level $ArbeiterStufe)"
    foreach ($n in $Arbeiter) {
        if ($Schnell) {
            $a = Lauf "arbeiter-$n" @("-replay", $replay, "-staticLOD", $ArbeiterStufe, "-noVSync", "-workers", "$n", "-quitAfter", "1800") 300
        } else {
            $a = Lauf "arbeiter-$n" @("-replay", $replay, "-staticLOD", $ArbeiterStufe, "-fixedTimeStep", "-noVSync", "-workers", "$n",
                                      "-cameraPath", $fahrt, "-quitAfter", "$gefechtFrames") 1800
        }
        $aw = Werte $a.log "FRAMES"
        $wz = Info $a.log "WORKERS"
        if ($aw) { Zeile ("Workers {0}: mean {1:N2} ms per frame, p95 {2:N2} ms, p99 {3:N2} ms; {4:N0} s run time; {5}; {6}" -f $n, $aw.mean, $aw.p95, $aw.p99, $a.dauer, $a.grund, $wz) }
        else { Zeile "Workers ${n}: no measurements ($($a.grund))" }
        $arbeiterErgebnisse += [pscustomobject]@{ n = $n; w = $aw }
    }
}

# ---- 4b. Effektlauf
$effektErgebnisse = @()
if ($Effekte) {
    Zeile ""
    Zeile "== Effect run (level $ArbeiterStufe, half battle section)"
    $basis = @("fxaa", "sharpen", "softparticles", "colorgrade", "particlelight", "particleground")
    $varianten = @(@{ n = "level unchanged"; a = @() }, @{ n = "without any effects"; a = @("-d3d11Effects", "none") })
    foreach ($e in $basis) {
        $rest = ($basis | Where-Object { $_ -ne $e }) -join ","
        $varianten += @{ n = "without $e"; a = @("-d3d11Effects", $rest) }
    }
    $nr = 0
    foreach ($v in $varianten) {
        $nr++
        $a = Lauf "effekt-$nr" (@("-replay", $replay, "-staticLOD", $ArbeiterStufe, "-fixedTimeStep", "-noVSync", "-cameraPath", $fahrt,
                                  "-quitAfter", "$([int]($gefechtFrames / 2))") + $v.a) 1800
        $aw = Werte $a.log "FRAMES"
        if ($aw) { Zeile ("{0}: mean {1:N2} ms per frame, p95 {2:N2} ms; {3:N0} s; {4}" -f $v.n, $aw.mean, $aw.p95, $a.dauer, $a.grund) }
        else { Zeile "$($v.n): no measurements ($($a.grund))" }
        $effektErgebnisse += [pscustomobject]@{ n = $v.n; w = $aw; lauf = "effekt-$nr" }
    }
}

# ---- 4c. Schalterlauf
$schalterErgebnisse = @()
if ($Schalter) {
    Zeile ""
    Zeile "== Switch run (level $ArbeiterStufe, half battle section)"
    $iniPfad = Join-Path $Spielordner "ProjectData\INI\GameLODOverride.ini"
    if (-not (Test-Path $iniPfad)) { throw "GameLODOverride.ini not found: $iniPfad" }
    $latin1 = [System.Text.Encoding]::GetEncoding(28591)
    $original = [System.IO.File]::ReadAllBytes($iniPfad)
    $text = $latin1.GetString($original)
    function IniVariante([string]$ini, [string]$stufe, [hashtable]$werte) {
        $m = [regex]::Match($ini, "(?ms)^StaticGameLOD\s*=\s*$stufe\b.*?(?=^StaticGameLOD\s*=|\z)")
        if (-not $m.Success) { throw "Level $stufe not in the INI" }
        $block = $m.Value
        foreach ($k in $werte.Keys) {
            $re = "(?m)^(\s*$k\s*=\s*).*?(\r?)$"
            if (-not [regex]::IsMatch($block, $re)) { throw "Entry $k missing in level $stufe" }
            $block = [regex]::Replace($block, $re, { param($mm) $mm.Groups[1].Value + $werte[$k] + $mm.Groups[2].Value })
        }
        return $ini.Substring(0, $m.Index) + $block + $ini.Substring($m.Index + $m.Length)
    }
    $varianten = @(
        @{ n = "level unchanged"; w = @{} },
        @{ n = "without cloud shadows (UseCloudMap)"; w = @{ UseCloudMap = "No" } },
        @{ n = "without light map (UseLightMap)"; w = @{ UseLightMap = "No" } },
        @{ n = "particles 1000 (MaxParticleCount)"; w = @{ MaxParticleCount = "1000" } },
        @{ n = "without shadow decals (UseShadowDecals)"; w = @{ UseShadowDecals = "No" } },
        @{ n = "Anisotropie 1 (TerrainAnisotropy)"; w = @{ TerrainAnisotropy = "1" } },
        @{ n = "without tree sway (UseTreeSway)"; w = @{ UseTreeSway = "No" } },
        @{ n = "without soft water edges (ShowSoftWaterEdge)"; w = @{ ShowSoftWaterEdge = "No" } },
        @{ n = "Panzerspuren 20 (MaxTankTrackEdges)"; w = @{ MaxTankTrackEdges = "20" } },
        @{ n = "all together"; w = @{ UseCloudMap = "No"; UseLightMap = "No"; MaxParticleCount = "1000"; UseShadowDecals = "No";
                                     TerrainAnisotropy = "1"; UseTreeSway = "No"; ShowSoftWaterEdge = "No"; MaxTankTrackEdges = "20" } }
    )
    try {
        $nr = 0
        foreach ($v in $varianten) {
            $nr++
            [System.IO.File]::WriteAllBytes($iniPfad, $latin1.GetBytes((IniVariante $text $ArbeiterStufe $v.w)))
            $a = Lauf "schalter-$nr" @("-replay", $replay, "-staticLOD", $ArbeiterStufe, "-fixedTimeStep", "-noVSync", "-cameraPath", $fahrt,
                                       "-quitAfter", "$([int]($gefechtFrames / 2))") 1800
            $aw = Werte $a.log "FRAMES"
            if ($aw) { Zeile ("{0}: mean {1:N2} ms per frame, p95 {2:N2} ms; {3:N0} s; {4}" -f $v.n, $aw.mean, $aw.p95, $a.dauer, $a.grund) }
            else { Zeile "$($v.n): no measurements ($($a.grund))" }
            $schalterErgebnisse += [pscustomobject]@{ n = $v.n; w = $aw; lauf = "schalter-$nr" }
        }
    } finally {
        [System.IO.File]::WriteAllBytes($iniPfad, $original)
        Zeile "GameLODOverride.ini restored."
    }
}

# ---- 4d. Aufloesungslauf
$aufErgebnisse = @()
if ($Aufloesung) {
    Zeile ""
    Zeile "== Resolution run (level $ArbeiterStufe, half battle section)"
    $merkB = $Breite; $merkH = $Hoehe
    try {
        $nr = 0
        foreach ($r in @(@(1280, 720), @(1600, 900), @(1920, 1080))) {
            $nr++
            $Breite = $r[0]; $Hoehe = $r[1]
            $a = Lauf "aufloesung-$nr" @("-replay", $replay, "-staticLOD", $ArbeiterStufe, "-fixedTimeStep", "-noVSync", "-cameraPath", $fahrt,
                                         "-quitAfter", "$([int]($gefechtFrames / 2))") 1800
            $aw = Werte $a.log "FRAMES"
            $name = "$($r[0]) x $($r[1])"
            if ($aw) { Zeile ("{0}: mean {1:N2} ms per frame, p95 {2:N2} ms; {3:N0} s; {4}" -f $name, $aw.mean, $aw.p95, $a.dauer, $a.grund) }
            else { Zeile "${name}: no measurements ($($a.grund))" }
            $aufErgebnisse += [pscustomobject]@{ n = $name; w = $aw; lauf = "aufloesung-$nr" }
        }
    } finally { $Breite = $merkB; $Hoehe = $merkH }
}

# ---- 4e. Renderskalierungslauf
$rsErgebnisse = @()
if ($Renderskalierung) {
	Zeile ""
	Zeile "== Render scale run (level $ArbeiterStufe, half battle section)"
	$merkB = $Breite; $merkH = $Hoehe
	$kleinster = ($Anteile | Where-Object { $_ -lt 0.999 } | Sort-Object | Select-Object -First 1)
	$plan = @()
	foreach ($r in @(@(1280, 720), @(1600, 900), @(1920, 1080))) {
		foreach ($s in $Anteile) { $plan += @{ b = $r[0]; h = $r[1]; s = $s; f = "bicubic" } }
	}
	if ($kleinster) {
		foreach ($f in @("bilinear", "cas")) { $plan += @{ b = 1920; h = 1080; s = $kleinster; f = $f } }
	}
	try {
		$nr = 0
		foreach ($p in $plan) {
			$nr++
			$Breite = $p.b; $Hoehe = $p.h
			$anteil = $p.s.ToString([System.Globalization.CultureInfo]::InvariantCulture)
			$a = Lauf "rs-$nr" @("-replay", $replay, "-staticLOD", $ArbeiterStufe, "-fixedTimeStep", "-noVSync", "-cameraPath", $fahrt,
								 "-renderScale", $anteil, "-renderScaleFilter", $p.f, "-gpuTiming",
								 "-shotDir", (Join-Path $Ausgabe "bilder-rs-$nr"), "-shotEvery", "$([int]($gefechtFrames / 4))",
								 "-quitAfter", "$([int]($gefechtFrames / 2))") 1800
			$aw = Werte $a.log "FRAMES"
			$g = @{ szene = (GpuMs $a.log "scene"); hoch = (GpuMs $a.log "upscale"); bild = (GpuMs $a.log "frame") }
			$name = "$($p.b) x $($p.h), share $anteil, $($p.f)"
			if ($aw) { Zeile ("{0}: mean {1:N2} ms per frame, p95 {2:N2} ms; GPU scene {3} ms, upscaling {4} ms, frame {5} ms; {6:N0} s; {7}" -f $name, $aw.mean, $aw.p95, $g.szene, $g.hoch, $g.bild, $a.dauer, $a.grund) }
			else { Zeile "${name}: no measurements ($($a.grund))" }
			$rsErgebnisse += [pscustomobject]@{ n = $name; w = $aw; g = $g; lauf = "rs-$nr" }
		}
	} finally { $Breite = $merkB; $Hoehe = $merkH }
}

# ---- 5. Crash reports and summary
$abst = Absturz $seit
Zeile ""
if ($abst.Count -gt 0) {
    Zeile "NOTE: $($abst.Count) crash report(s) during the test: $($abst.Name -join ', ')"
    foreach ($a in $abst) { Copy-Item $a.FullName (Join-Path $Ausgabe ("Absturz-" + $a.Name)) -Recurse -ErrorAction SilentlyContinue }
} else { Zeile "No crash reports." }

$md = @("# Hardware test $env:COMPUTERNAME ($(Get-Date -Format 'yyyy-MM-dd HH:mm'))", "")
$md += $sys | ForEach-Object { "- $_" }
$md += ""
$md += "| Level | Real time mean (ms) | Frames/s | p95 | p99 | Battle mean (ms) | Battle p95 | Effects |"
$md += "|---|---|---|---|---|---|---|---|"
foreach ($x in $ergebnisse) {
    $em = if ($x.echt) { "{0:N1}" -f $x.echt.mean } else { "-" }
    $fps = if ($x.echt) { "{0:N0}" -f (1000 / $x.echt.mean) } else { "-" }
    $e95 = if ($x.echt) { "{0:N1}" -f $x.echt.p95 } else { "-" }
    $e99 = if ($x.echt) { "{0:N1}" -f $x.echt.p99 } else { "-" }
    $gm = if ($x.gefecht) { "{0:N2}" -f $x.gefecht.mean } else { "-" }
    $g95 = if ($x.gefecht) { "{0:N2}" -f $x.gefecht.p95 } else { "-" }
    $fl = if ($x.effekte -match "flags (0x[0-9A-Fa-f]+)") { $Matches[1] } else { "-" }
    $md += "| $($x.stufe) | $em | $fps | $e95 | $e99 | $gm | $g95 | $fl |"
}
if ($arbeiterErgebnisse.Count -gt 0) {
    $md += ""
    $md += "Worker count (level $ArbeiterStufe; the automatic choice takes logical processors minus 2, at least 1; 0 = serial):"
    $md += ""
    $md += "| Workers | mean (ms) | p95 | p99 |"
    $md += "|---|---|---|---|"
    foreach ($x in $arbeiterErgebnisse) {
        if ($x.w) { $md += ("| {0} | {1:N2} | {2:N2} | {3:N2} |" -f $x.n, $x.w.mean, $x.w.p95, $x.w.p99) }
        else { $md += "| $($x.n) | - | - | - |" }
    }
}
if ($effektErgebnisse.Count -gt 0) {
    $md += ""
    $md += "Effect run (level $ArbeiterStufe, half battle section, fixed time step):"
    $md += ""
    $md += "| Variant | mean (ms) | p95 | Run |"
    $md += "|---|---|---|---|"
    foreach ($x in $effektErgebnisse) {
        if ($x.w) { $md += ("| {0} | {1:N2} | {2:N2} | {3} |" -f $x.n, $x.w.mean, $x.w.p95, $x.lauf) }
        else { $md += "| $($x.n) | - | - | $($x.lauf) |" }
    }
}
if ($schalterErgebnisse.Count -gt 0) {
    $md += ""
    $md += "Switch run (level $ArbeiterStufe, half battle section, fixed time step):"
    $md += ""
    $md += "| Variant | mean (ms) | p95 | Run |"
    $md += "|---|---|---|---|"
    foreach ($x in $schalterErgebnisse) {
        if ($x.w) { $md += ("| {0} | {1:N2} | {2:N2} | {3} |" -f $x.n, $x.w.mean, $x.w.p95, $x.lauf) }
        else { $md += "| $($x.n) | - | - | $($x.lauf) |" }
    }
}
if ($aufErgebnisse.Count -gt 0) {
    $md += ""
    $md += "Resolution run (level $ArbeiterStufe, half battle section, fixed time step):"
    $md += ""
    $md += "| Resolution | mean (ms) | p95 | Run |"
    $md += "|---|---|---|---|"
    foreach ($x in $aufErgebnisse) {
        if ($x.w) { $md += ("| {0} | {1:N2} | {2:N2} | {3} |" -f $x.n, $x.w.mean, $x.w.p95, $x.lauf) }
        else { $md += "| $($x.n) | - | - | $($x.lauf) |" }
    }
}
$md += ""
if ($rsErgebnisse.Count -gt 0) {
	$md += ""
	$md += "Render scale run (level $ArbeiterStufe, half battle section, fixed time step; GPU times from the time stamps, mean per frame):"
	$md += ""
	$md += "| Resolution, share, filter | mean (ms) | p95 | GPU scene (ms) | GPU upscaling (ms) | GPU frame (ms) | Run |"
	$md += "|---|---|---|---|---|---|---|"
	foreach ($x in $rsErgebnisse) {
		$gs = if ($null -ne $x.g.szene) { "{0:N2}" -f $x.g.szene } else { "-" }
		$gh = if ($null -ne $x.g.hoch) { "{0:N2}" -f $x.g.hoch } else { "-" }
		$gb = if ($null -ne $x.g.bild) { "{0:N2}" -f $x.g.bild } else { "-" }
		if ($x.w) { $md += ("| {0} | {1:N2} | {2:N2} | {3} | {4} | {5} | {6} |" -f $x.n, $x.w.mean, $x.w.p95, $gs, $gh, $gb, $x.lauf) }
		else { $md += "| $($x.n) | - | - | $gs | $gh | $gb | $($x.lauf) |" }
	}
}
$md += "Utilization per run (mean / p95 in percent, samples every 3 s from second 15; game CPU in percent of all logical processors, 25 % at 4 threads = one thread fully loaded; GPU = 3D engine of the game process):"
$md += ""
$md += "| Run | CPU total | Game CPU | GPU | Samples |"
$md += "|---|---|---|---|---|"
function Cell($x) { if ($null -eq $x.m) { return "-" } else { return ("{0:N0} / {1:N0}" -f $x.m, $x.p95) } }
foreach ($a in $auslastung) {
    $md += "| $($a.lauf) | $(Cell $a.cpu) | $(Cell $a.spiel) | $(Cell $a.gpu) | $($a.cpu.n) |"
}
$md += ""
$md += "Procedure in detail:"
$md += ""
$md += ($bericht | ForEach-Object { "    $_" })
$md | Set-Content -Encoding UTF8 (Join-Path $Ausgabe "summary.md")
Write-Host ""
Write-Host "Done. Result: $Ausgabe  (summary.md, system.txt, *.crc)"
