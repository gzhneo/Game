#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Fetches Apache OpenOffice 4.1.15 (Linux x86-64, German) for tools/babylon/office_test.sh --openoffice and
# unpacks the packages without installing them into a folder. OpenOffice is a successor of the old Sun office suite;
# it reads .xlsx but writes only .ods and .csv. The checksum comes from archive.apache.org.
#
#   tools/babylon/openoffice_holen.sh [target folder]     (default: /tmp/cnc-gate/openoffice)
#
# Then: tools/babylon/office_test.sh --openoffice <target folder>/opt/openoffice4/program
set -eu
DEST="${1:-${GATE_DIR:-${TMPDIR:-/tmp}/cnc-gate}/openoffice}"
URL=https://archive.apache.org/dist/openoffice/4.1.15/binaries/de/Apache_OpenOffice_4.1.15_Linux_x86-64_install-deb_de.tar.gz
DL="$(mktemp -d)"
trap 'rm -rf "$DL"' EXIT
curl -sS --fail --max-time 900 -o "$DL/aoo.tar.gz" "$URL"
expected=$(curl -sS --fail "$URL.sha256" | cut -d' ' -f1)
actual=$(sha256sum "$DL/aoo.tar.gz" | cut -d' ' -f1)
if [ "$expected" != "$actual" ]; then
	echo "Checksum mismatch: $actual instead of $expected"
	exit 1
fi
mkdir -p "$DL/x" "$DEST"
tar -xzf "$DL/aoo.tar.gz" -C "$DL/x"
for f in "$DL"/x/*/DEBS/*.deb; do
	dpkg -x "$f" "$DEST"
done
echo "Apache OpenOffice in $DEST/opt/openoffice4/program"
