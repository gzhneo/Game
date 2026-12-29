#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Compares the game's list (-dumpFileIndex) with that of VfsDump.

    vergleichen.py <list of the game> <list of VfsDump>

Exit code 0 if both lists assign every path to the same archive. Otherwise the script names the
number of differences per kind and the first examples. A path that the game lists with `-` was not
findable in the old code (path without extension); the new file system finds
it. Such paths are named separately and do not count as a difference. The lists are read byte-exact (Latin-1),
line endings CRLF and LF count as equal.
"""
import sys


def lesen(pfad):
    eintraege = {}
    with open(pfad, "rb") as f:
        for zeile in f.read().decode("latin-1").splitlines():
            if not zeile:
                continue
            schluessel, _, archiv = zeile.partition("\t")
            eintraege[schluessel] = archiv
    return eintraege


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    spiel, neu = lesen(sys.argv[1]), lesen(sys.argv[2])
    nur_spiel = sorted(set(spiel) - set(neu))
    nur_neu = sorted(set(neu) - set(spiel))
    alt_unerreichbar = sorted(k for k in set(spiel) & set(neu) if spiel[k] == "-")
    anders = sorted(k for k in set(spiel) & set(neu) if spiel[k] != neu[k] and spiel[k] != "-")
    print(f"game {len(spiel)} paths, VfsDump {len(neu)} paths")
    print(f"only in the game {len(nur_spiel)}, only in VfsDump {len(nur_neu)}, other archive {len(anders)}")
    for k in alt_unerreichbar:
        print(f"  not findable in the old code, now from {neu[k]}: {k}")
    for titel, liste, zeigen in (("only in the game", nur_spiel, lambda k: spiel[k]),
                                 ("only in VfsDump", nur_neu, lambda k: neu[k]),
                                 ("other archive", anders, lambda k: f"game {spiel[k]}, VfsDump {neu[k]}")):
        for k in liste[:10]:
            print(f"  {titel}: {k}  ({zeigen(k)})")
    gleich = not (nur_spiel or nur_neu or anders)
    print("equal" if gleich else "DIFFERENT")
    return 0 if gleich else 1


if __name__ == "__main__":
    sys.exit(main())
