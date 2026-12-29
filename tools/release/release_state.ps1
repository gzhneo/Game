# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# State of the GitHub release for a tag, for the release workflow: writes "none" or "draft". Fails for a published
# release, whose files people have downloaded already and must not change, and if the state cannot be found out.
#
# Call: tools\release\release_state.ps1 <tag>      (needs gh and GH_TOKEN)

param([Parameter(Mandatory = $true)][string]$Tag)

$ErrorActionPreference = "Stop"

$answer = (gh release view $Tag --json isDraft 2>&1 | Out-String).Trim()
if ($LASTEXITCODE -ne 0) {
	if ($answer -match "release not found") {
		$global:LASTEXITCODE = 0	# an expected answer; GitHub Actions fails a step whose last exit code is not 0
		return "none"
	}
	throw "State of release $Tag unknown: $answer"
}
if ((ConvertFrom-Json $answer).isDraft -ne $true) {
	throw "Release $Tag is already published. Raise VERSION_TEXT in Code/App/BuildVersion.h for a new version."
}
return "draft"
