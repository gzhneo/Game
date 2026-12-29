# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Stores the source of the FFmpeg DLLs for a release (LGPL 2.1: the source belongs in
# the same place as the setup):
#   ffmpeg-<ref>-source.tar.gz         the FFmpeg release that vcpkg built
#   ffmpeg-vcpkg-port-<version>.zip    the vcpkg port with its patches and build options
# Version and source are in vcpkg's SPDX file of the build; the port comes from the vcpkg state of the
# builtin-baseline in vcpkg.json. The script checks that the port there is exactly the version that was built and that
# the source has the checksum of the port.
#
# Call: tools\release\ffmpeg_quelle.ps1 -Ziel <folder> [-Installed build-x64\vcpkg_installed\x64-windows]

param(
	[Parameter(Mandatory = $true)][string]$Ziel,
	[string]$Installiert = "build-x64\vcpkg_installed\x64-windows"
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$spdxDatei = Join-Path $Installiert "share\ffmpeg\vcpkg.spdx.json"
if (-not (Test-Path $spdxDatei)) { throw "SPDX file missing: $spdxDatei (build first)" }
$spdx = Get-Content $spdxDatei -Raw | ConvertFrom-Json
$portVersion = ($spdx.packages | Where-Object { $_.name -eq "ffmpeg" }).versionInfo          # e.g. 9.0.1#1
$quelle = ($spdx.packages | Where-Object { $_.name -eq "ffmpeg/ffmpeg" }).downloadLocation   # git+https://github.com/ffmpeg/ffmpeg@n9.0.1
if (-not $portVersion -or $quelle -notmatch "github\.com/ffmpeg/ffmpeg@(.+)$") { throw "unexpected SPDX data: $portVersion / $quelle" }
$ref = $Matches[1]
$version, $portRevision = $portVersion.Split("#")
if (-not $portRevision) { $portRevision = "0" }

New-Item -ItemType Directory -Force $Ziel | Out-Null

# Port from the vcpkg state of the baseline: only that one commit, fetched shallow.
$baseline = (Get-Content (Join-Path $repo "vcpkg.json") -Raw | ConvertFrom-Json).'builtin-baseline'
$arbeit = Join-Path ([IO.Path]::GetTempPath()) "gzh-vcpkg-$baseline"
if (-not (Test-Path (Join-Path $arbeit ".git"))) {
	git init -q $arbeit
	git -C $arbeit remote add origin https://github.com/microsoft/vcpkg.git
}
git -C $arbeit fetch -q --depth 1 origin $baseline
if ($LASTEXITCODE -ne 0) { throw "vcpkg commit $baseline cannot be fetched" }
$eintraege = (git -C $arbeit show "FETCH_HEAD:versions/f-/ffmpeg.json" | Out-String | ConvertFrom-Json).versions
$eintrag = $eintraege | Where-Object {
	$v = if ($_.version) { $_.version } elseif ($_.'version-semver') { $_.'version-semver' } elseif ($_.'version-string') { $_.'version-string' } else { $_.'version-date' }
	$v -eq $version -and [int]$_.'port-version' -eq [int]$portRevision
} | Select-Object -First 1
if (-not $eintrag) { throw "ffmpeg $portVersion is not in the version list of the baseline $baseline" }
$baum = git -C $arbeit rev-parse "FETCH_HEAD:ports/ffmpeg"
if ($baum -ne $eintrag.'git-tree') {
	throw "ports/ffmpeg of the baseline ($baum) is not the state of ffmpeg $portVersion ($($eintrag.'git-tree')); override in the manifest?"
}
$portArchiv = Join-Path $Ziel "ffmpeg-vcpkg-port-$version-$portRevision.zip"
git -C $arbeit archive --format=zip --prefix "ffmpeg-vcpkg-port/" -o $portArchiv "FETCH_HEAD:ports/ffmpeg"
if ($LASTEXITCODE -ne 0) { throw "Port archive not created" }
"vcpkg-Port: $portArchiv (vcpkg $baseline, ports/ffmpeg $baum)"

# The same archive that vcpkg built from, checked against the SHA-512 in the port.
$portfile = git -C $arbeit show "FETCH_HEAD:ports/ffmpeg/portfile.cmake" | Out-String
if ($portfile -notmatch '(?s)vcpkg_from_github\([^)]*?REPO\s+ffmpeg/ffmpeg\s[^)]*?SHA512\s+([0-9a-fA-F]{128})\s') { throw "SHA-512 of the FFmpeg source not found in the port" }
$quellArchiv = Join-Path $Ziel "ffmpeg-$ref-source.tar.gz"
& (Join-Path $PSScriptRoot "vcpkg_download.ps1") "https://github.com/ffmpeg/ffmpeg/archive/$ref.tar.gz" $Matches[1] $quellArchiv
if ($LASTEXITCODE -ne 0) { throw "FFmpeg source $ref cannot be downloaded or has the wrong SHA-512" }
"FFmpeg source: $quellArchiv ($([int]((Get-Item $quellArchiv).Length / 1MB)) MB, SHA-512 checked)"
