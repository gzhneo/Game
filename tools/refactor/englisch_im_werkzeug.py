#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Report German text in the published tools, tests, data and top-level documents.

Everything in the published tree is English. A line counts as German if it has an umlaut or sharp s, or one of a
list of words that do not occur in English text (also in the transliterated spelling ae/oe/ue). Code/ is not scanned
(its comments are checked by texte_im_code.py), and neither are the files that are left out of the published tree
(tools/oeffentlich/ausschluss.txt, if present). Exceptions go into englisch_ausnahmen.txt, one path or folder prefix
per line (German game texts used as test data, names of the German EA archives, and so on).

Usage:
    python tools/refactor/englisch_im_werkzeug.py [--dateien] [--alle]   # exit code 1 on findings; --dateien lists per file,
    # --alle ignores the exception list
"""
import fnmatch
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
AUSNAHMEN = os.path.join(HERE, 'englisch_ausnahmen.txt')
AUSSCHLUSS = os.path.join(ROOT, 'tools', 'oeffentlich', 'ausschluss.txt')
TEXT = ('.py', '.sh', '.ps1', '.cmd', '.txt', '.md', '.ini', '.json', '.html', '.cmake', '.hlsl', '.tsv', '.yml', '.yaml',
        '.csv', '.pro', '.ui', '.qss', '.js', '.bat')
# Function words and verbs that German text has and English text does not: one hit marks the line.
STARK = {
	'und', 'oder', 'nicht', 'wird', 'werden', 'wurde', 'wurden', 'ohne', 'wenn', 'dann', 'sind', 'keine', 'keiner',
	'keinen', 'kein', 'auch', 'nur', 'noch', 'dass', 'weil', 'aber', 'damit', 'dazu', 'danach', 'davor', 'dabei',
	'sowie', 'jede', 'jeder', 'jedes', 'jeden', 'diese', 'dieser', 'dieses', 'diesen', 'eine', 'einer', 'einen',
	'einem', 'eines', 'nach', 'durch', 'gegen', 'zwischen', 'bzw', 'etwa', 'beim', 'zum', 'zur', 'vom', 'ins',
	'gelesen', 'geschrieben', 'geprüft', 'gepruft', 'ueber', 'fuer', 'waehrend', 'zurueck', 'muessen', 'koennen',
	'moeglich', 'verhindert', 'ersetzt', 'wählt', 'waehlt', 'nimmt', 'liegt', 'liegen', 'steht', 'stehen', 'gibt',
	'geht', 'läuft', 'laeuft', 'braucht', 'brauchen', 'zeigt', 'zeigen', 'enthält', 'enthaelt',
	'erzeugt', 'schreibt', 'liest', 'legt', 'lässt', 'laesst', 'prüft', 'prueft', 'baut', 'startet', 'beendet',
	'meldet', 'findet', 'hängt', 'haengt', 'setzt', 'führt', 'fuehrt', 'gilt', 'heißt', 'kommt', 'kommen', 'folgt',
	'fehlt', 'fehlen', 'einmal', 'unveraendert', 'beziehungsweise', 'Rueckgabewert', 'Rückgabewert', 'holt',
	'zweier', 'durchgehend', 'Wackler', 'bestanden', 'Selbsttest', 'Selbsttests', 'Varianten', 'Prüfungen',
	'Pruefungen', 'Prüfgang', 'Pruefgang', 'Pruefung', 'Prüfung', 'Datei', 'Dateien', 'Ordner', 'Ordnern',
	'Fehler', 'Ausgabe', 'Abweichung', 'Einträge', 'Eintraege', 'Zeichenkette', 'Zeichenketten', 'Werkzeug',
	'Vorgabe', 'Voraussetzung', 'Ablage', 'Schalter', 'Gastgeber', 'Mitspieler',
	'Läufe'}
STARK_KLEIN = {w.lower() for w in STARK if w[0].islower()} | {
	'partie', 'partien', 'weile', 'hauptmenue', 'hauptmenü', 'menue', 'menues', 'menü', 'rueckfrage', 'rückfrage',
	'punkteanzeige', 'spielmenue', 'beenden', 'schliessen', 'schließen', 'wirkung', 'verlassen', 'starten', 'oeffnen',
	'öffnen', 'waehlen', 'weiterspielen', 'knopf', 'merkpunkt',
	'wiederholt', 'gewonnen', 'ausserhalb', 'außerhalb', 'weiter', 'zurueck', 'zurück', 'ebenso', 'danach', 'zuerst',
	'alle', 'laufordner', 'jeweils', 'beide', 'beiden', 'anderen', 'andere', 'anderer', 'solche', 'welche', 'welcher', 'sollen', 'soll',
	'muss', 'müssen', 'dürfen', 'duerfen', 'kann', 'können', 'gleich', 'gleiche', 'gleichen', 'selbe', 'selben'}
# Words that are also ordinary English or common identifiers: counted only with a second hit in the line.
SCHWACH = {
	'der', 'die', 'das', 'dem', 'den', 'des', 'im', 'am', 'mit', 'von', 'zu', 'für', 'fuer', 'als', 'ob', 'wie', 'wo',
	'es', 'er', 'sie', 'bleibt', 'bleiben', 'wir', 'man', 'alles', 'jetzt', 'schon', 'bei', 'vor', 'Bau', 'Stand', 'Wert',
	'Werte', 'Werten', 'Zahl', 'Zahlen', 'Zeile', 'Zeilen', 'Name', 'Namen', 'Karte', 'Bild', 'Bilder', 'Boden',
	'Licht', 'Gast', 'Zeit', 'Sekunden', 'Stunden', 'Minuten', 'Standard', 'Spiel', 'Lauf', 'Farbe', 'Farben',
	'Wasser', 'Himmel', 'Schatten', 'Sprache', 'Quelle', 'Ergebnis', 'Eingabe', 'Partie', 'Gegner', 'Spieler',
	'Einheiten', 'Gelände', 'Gelaende', 'Gebäude', 'Gebaeude', 'Verbindung', 'Zuschauer', 'Rechner', 'Rechnern', 'Treffpunkt', 'Beispiel', 'Zeichen', 'Aufruf',
	'Aufrufe', 'Hinweis', 'Eintrag', 'Gefecht', 'Computerspieler', 'Text', 'Texte'}
STARK_UND_SCHWACH = 2
# Capitalised German words that tools print as status words or markers; they count even when the word is all capitals
# or the only token inside quotes (a quoted token is otherwise taken for a key).
GROSS = {'FEHLER', 'FEHLBAU', 'WARNUNG', 'ABBRUCH', 'FERTIG', 'ERFOLG', 'GESCHEITERT', 'BESTANDEN', 'ACHTUNG', 'HINWEIS',
         'FEHLT', 'FEHLEN', 'FEHLGESCHLAGEN', 'ABGEBROCHEN', 'ÜBERSPRUNGEN', 'UEBERSPRUNGEN', 'GEFUNDEN', 'GRUEN', 'GRÜN',
         'NICHT', 'KEIN', 'KEINE', 'UND', 'ODER'}
# Names of sub-commands and switches of the tools (German names stay, so that calls keep working).
ERLAUBT = {'auswertung', 'ursachen', 'verlauf', 'planvergleich', 'ergebnisse', 'bauen', 'ablegen', 'archiv', 'zuordnung',
           'auswahl', 'pfade', 'pfad', 'lauf', 'serie', 'ergebnis', 'dauer', 'abnahme', 'absturz', 'lecksuche', 'streifen', 'klumpen', 'kern',
           'saum', 'bewegung', 'bilder', 'breite', 'farbe', 'periode', 'faktor', 'anteil', 'laenge', 'anzahl', 'staerke', 'flecken', 'tiefe', 'winkel', 'deck', 'strich', 'linie', 'schraeg', 'wechsel', 'leiter', 'fuge', 'laengsfuge', 'streifen', 'schwellen', 'schiene', 'oel', 'schmutz', 'risse', 'flicken', 'zebra', 'belag', 'rand', 'deko', 'massstab', 'glatt', 'strahl', 'bogen', 'verblassen', 'liste', 'vergleich', 'vorher', 'nachher', 'wald', 'referenz', 'heute', 'lauf', 'fassung', 'menue', 'partie', 'foto', 'stufe', 'ziel', 'arbeit', 'aus', 'packen', 'zeigen', 'vorbereiten', 'backen', 'pruefen', 'paket', 'auftrag', 'jahreszeit', 'wachsen', 'vorschau', 'ansicht', 'blattsatz', 'direkt', 'relais', 'variante', 'laden', 'kacheln', 'bestand', 'seite', 'nachweis', 'kandidaten', 'spiel', 'szenen', 'menues', 'quer', 'rundum', 'rand', 'suche', 'entpacke', 'packe', 'schritte', 'textur', 'modell', 'variante', 'gruen', 'wiederaufbau', 'loch', 'deckung'}
WOERTERBUCH = os.path.join(HERE, 'englisch_woerter.txt')
_woerter = None


def ausschluss():
	regeln = []
	if os.path.exists(AUSSCHLUSS):
		with open(AUSSCHLUSS, encoding='utf-8') as f:
			for z in f:
				z = z.strip()
				if z and not z.startswith('#'):
					regeln.append((z.startswith('!'), z[1:] if z.startswith('!') else z))
	return regeln


def im_stand(rel, regeln):
	drin = True
	for aufnehmen, muster in regeln:
		if (rel.startswith(muster) if muster.endswith('/') else fnmatch.fnmatchcase(rel, muster)):
			drin = aufnehmen
	return drin


def dateiliste():
	try:
		aus = subprocess.run(['git', '-C', ROOT, 'ls-files', '-z'], check=True, capture_output=True).stdout
		return [p for p in aus.decode('utf-8', 'replace').split('\0') if p]
	except Exception:
		alle = []
		for d, dirs, fs in os.walk(ROOT):
			dirs[:] = [x for x in dirs if x not in ('.git', '__pycache__')]
			alle += [os.path.relpath(os.path.join(d, f), ROOT).replace(os.sep, '/') for f in fs]
		return alle


def woerter():
	global _woerter
	if _woerter is None:
		_woerter = set()
		if os.path.exists(WOERTERBUCH):
			with open(WOERTERBUCH, encoding='utf-8') as f:
				_woerter = {z.strip() for z in f if z.strip() and not z.startswith('#')}
	return _woerter


def ist_deutsch(zeile):
	zeile = zeile.replace('plug-in', 'plugin')
	if re.search('[äöüÄÖÜß]', zeile):
		return True
	stark = 0
	schwach = 0
	for m in re.finditer(r'[A-Za-zäöüÄÖÜß]+', zeile):
		w = m.group(0)
		if w in GROSS and not (zeile[m.start() - 1:m.start()] == '_' or zeile[m.end():m.end() + 1] == '_'):
			stark += 1
			continue
		if len(w) > 2 and w.isupper():
			continue
		if zeile[:m.start()].count('`') % 2 == 1 and '`' in zeile[m.end():]:
			continue
		# A quoted single token is a key or an identifier, not a sentence.
		if w.lower() in ERLAUBT:
			continue
		if re.search(r'["\'][^"\'\s]*' + re.escape(w) + r'[^"\'\s]*["\']', zeile):
			continue
		vor = zeile[m.start() - 1] if m.start() else ' '
		nach = zeile[m.end():m.end() + 2] + '  '
		# Part of a path, an identifier or a switch name, not a word of running text.
		if vor in '_/\\$.:=%' or nach[0] in '_/\\=' or (nach[0] == '.' and nach[1].isalpha()) or (nach[0] == '-' and (nach[1].isalnum() or nach[1] == '$')) or (vor == '-' and zeile[max(0, m.start() - 2)] in ' \t-("'):
			continue
		if re.match(r'\s*=[^=]', zeile[m.end():]) or re.search(r'(function|def|class|param)\s+$', zeile[:m.start()]):
			continue
		if w in STARK or w.lower() in STARK_KLEIN or w.lower() in woerter():
			stark += 1
		elif w in SCHWACH:
			schwach += 1
	return stark >= 1 or schwach >= STARK_UND_SCHWACH


def texte_py(inhalt):
	"""(line number, text) of the comments and string literals of a Python source (identifiers are not text)."""
	import io
	import tokenize
	ergebnis = []
	try:
		for tok in tokenize.generate_tokens(io.StringIO(inhalt).readline):
			if tok.type in (tokenize.COMMENT, tokenize.STRING, getattr(tokenize, 'FSTRING_MIDDLE', -1)):
				s = tok.string
				if tok.type == tokenize.STRING:
					if re.search(r'\\[dDsSwW]', s):
						continue		# a regular expression over log lines of the game
					if re.match(r'[rRbB]*[fF]', s):
						for _ in range(3):
							s = re.sub(r'\{[^{}]*\}', ' ', s)		# the expressions of an f-string are code
				for i, z in enumerate(s.split('\n')):
					ergebnis.append((tok.start[0] + i, z))
	except (tokenize.TokenError, IndentationError, SyntaxError):
		return None
	return ergebnis


def texte_skript(inhalt):
	"""(line number, text) of the comments and quoted strings of a shell, PowerShell or CMake file."""
	ergebnis = []
	block = False
	for n, z in enumerate(inhalt.split('\n'), 1):
		if block:
			ergebnis.append((n, z))
			if '#>' in z:
				block = False
			continue
		if '<#' in z and '#>' not in z:
			block = True
			ergebnis.append((n, z))
			continue
		teile = []
		i = 0
		quote = None
		while i < len(z):
			c = z[i]
			if quote:
				if c == quote:
					quote = None
				else:
					teile.append(c)
			elif c in '"\'':
				quote = c
				teile.append(' ')
			elif c == '#':
				teile.append(' ' + z[i:])
				break
			i += 1
		ergebnis.append((n, ''.join(teile)))
	return ergebnis


def textzeilen(rel, inhalt):
	if rel.endswith('.py'):
		r = texte_py(inhalt)
		if r is not None:
			return r
	elif rel.endswith(('.sh', '.ps1', '.cmd', '.cmake', '.bat')) or os.path.basename(rel) == 'CMakeLists.txt':
		return texte_skript(inhalt)
	return list(enumerate(inhalt.split('\n'), 1))


def main():
	ausnahmen = []
	if os.path.exists(AUSNAHMEN) and '--alle' not in sys.argv:
		with open(AUSNAHMEN, encoding='utf-8') as f:
			ausnahmen = [z.strip() for z in f if z.strip() and not z.startswith('#')]
	regeln = ausschluss()
	je_datei = {}
	for rel in dateiliste():
		if rel.startswith(('Code/', 'docs/', '.git/', '.claude/', 'CLAUDE.md')) or rel.startswith('Data/Text/'):
			continue
		if not rel.endswith(TEXT) or not im_stand(rel, regeln):
			continue
		if any(rel == a or (a.endswith('/') and rel.startswith(a)) for a in ausnahmen):
			continue
		p = os.path.join(ROOT, rel)
		if not os.path.isfile(p):
			continue
		with open(p, encoding='utf-8', errors='replace') as f:
			inhalt = f.read()
		zeilen = inhalt.split('\n')
		for n, z in textzeilen(rel, inhalt):
			if ist_deutsch(z):
				je_datei.setdefault(rel, []).append((n, zeilen[n - 1].rstrip() if n <= len(zeilen) else z.rstrip()))
	gesamt = sum(len(v) for v in je_datei.values())
	for rel, zeilen in sorted(je_datei.items()):
		if '--dateien' in sys.argv:
			print('%5d %s' % (len(zeilen), rel))
		else:
			for n, z in zeilen[:3]:
				print('%s:%d: %s' % (rel, n, z[:140]))
	print('%d German lines in %d files' % (gesamt, len(je_datei)))
	return 1 if gesamt else 0


if __name__ == '__main__':
	sys.exit(main())
