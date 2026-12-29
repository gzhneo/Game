# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Download script for vcpkg (X_VCPKG_ASSET_SOURCES=x-script,...) in the release workflow. On the build machines of
# GitHub Actions github.com sometimes answers with 504 while the API is reachable. The script downloads the file
# first through the given address (with retries) and falls back for github.com:
#   .../releases/download/<tag>/<file>  -> asset through api.github.com (with GH_TOKEN, if set)
#   .../archive/<ref>.tar.gz or .zip   -> codeload.github.com (github.com redirects there anyway)
# The SHA-512 is checked; return value 0 only for a matching file.
#
# Call: tools\release\vcpkg_download.ps1 <url> <sha512> <target>

param(
	[Parameter(Mandatory = $true)][string]$Url,
	[Parameter(Mandatory = $true)][string]$Sha512,
	[Parameter(Mandatory = $true)][string]$Ziel
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

function Kopfzeilen([bool]$api)
{
	$h = @{ "User-Agent" = "gzhneo-release" }
	if ($api) {
		$h["Accept"] = "application/octet-stream"
		if ($env:GH_TOKEN) { $h["Authorization"] = "Bearer $env:GH_TOKEN" }
	}
	return $h
}

function Laden([string]$adresse, [bool]$api)
{
	for ($versuch = 1; $versuch -le 3; $versuch++) {
		try {
			Invoke-WebRequest -Uri $adresse -Headers (Kopfzeilen $api) -OutFile $Ziel -MaximumRedirection 10 -UseBasicParsing
			$ist = (Get-FileHash -Algorithm SHA512 $Ziel).Hash.ToLower()
			if ($ist -eq $Sha512.ToLower()) { return $true }
			Write-Host "vcpkg_download: wrong SHA-512 of $adresse ($ist)"
			return $false
		} catch {
			Write-Host "vcpkg_download: attempt $versuch for $adresse failed: $($_.Exception.Message)"
			Start-Sleep -Seconds (5 * $versuch)
		}
	}
	return $false
}

if (Laden $Url $false) { exit 0 }

if ($Url -match '^https://github\.com/([^/]+)/([^/]+)/releases/download/([^/]+)/([^/?]+)$') {
	$besitzer, $repo, $tag, $datei = $Matches[1], $Matches[2], $Matches[3], $Matches[4]
	$kopf = @{ "User-Agent" = "gzhneo-release"; "Accept" = "application/vnd.github+json" }
	if ($env:GH_TOKEN) { $kopf["Authorization"] = "Bearer $env:GH_TOKEN" }
	try {
		$release = Invoke-RestMethod -Uri "https://api.github.com/repos/$besitzer/$repo/releases/tags/$tag" -Headers $kopf
		$asset = $release.assets | Where-Object name -eq $datei | Select-Object -First 1
		if ($asset -and (Laden $asset.url $true)) { exit 0 }
	} catch {
		Write-Host "vcpkg_download: API for $besitzer/$repo $tag failed: $($_.Exception.Message)"
	}
} elseif ($Url -match '^https://github\.com/([^/]+)/([^/]+)/archive/(.+)\.(tar\.gz|zip)$') {
	$art = if ($Matches[4] -eq "zip") { "zip" } else { "tar.gz" }
	if (Laden "https://codeload.github.com/$($Matches[1])/$($Matches[2])/$art/$($Matches[3])" $false) { exit 0 }
}

Remove-Item -Force -ErrorAction SilentlyContinue $Ziel
exit 1
