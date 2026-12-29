/*
**	Command & Conquer Generals(tm) / Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**	Modified by GZH Neo, Copyright (C) 2026 GZH Neo
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////


#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include <memory>

#include "GameClient/LanguageFilter.h"
#include "Common/FileSystem.h"
#include "Common/file.h"
#include "Engine/Utf16.h"



LanguageFilter::LanguageFilter() 
{
	//Modified by Saad
	//Unnecessary
	//m_wordList.clear();
}

LanguageFilter::~LanguageFilter() {
	m_wordList.clear();
}

void LanguageFilter::init() {
	m_wordList.clear();

	// read in the file already.
	File *file1 = TheFileSystem->openFile(BadWordFileName, File::READ | File::BINARY);
	if (file1 == nullptr) {
		return;
	}

	// the file holds UTF-16 code units, each combined with the key
	constexpr Int MAX_WORD_UNITS = 128;
	UnsignedShort units[MAX_WORD_UNITS] = {};
	WideChar word[MAX_WORD_UNITS + 1];
	while (readWord(file1, units, MAX_WORD_UNITS)) {
		Int wordLen = 0;
		while (wordLen < MAX_WORD_UNITS && units[wordLen] != 0) {
			units[wordLen] = static_cast<UnsignedShort>(units[wordLen] ^ LANGUAGE_XOR_KEY);
			++wordLen;
		}
		if (wordLen == 0) {
			continue;
		}
		word[Engine::Utf16::decode(units, static_cast<size_t>(wordLen), word)] = 0;
		UnicodeString uniword(word);
		unHaxor(uniword);
		//DEBUG_LOG(("Just read %ls from the bad word file.  Entered as %ls\n", word, uniword.str()));
		m_wordList[uniword] = true;
	}

	file1->close();
	file1 = nullptr;
}

void LanguageFilter::reset() {
	init();
}

void LanguageFilter::update() {
}

wchar_t ignoredChars[] = L"-_*'\"";

void LanguageFilter::filterLine(UnicodeString &line) 
{
	auto buf = std::make_unique<WideChar[]>(line.getLength()+1);
	wcscpy(buf.get(), line.str());

	UnicodeString newLine(line);
	UnicodeString token(L"");

	// The tokens come in the order of the line, so each one is looked for behind the previous one.
	wchar_t *from = buf.get();
	while (newLine.nextToken(&token, UnicodeString(L" ;,.!?:=\\/><`~()&^%#\n\t"))) {
		wchar_t *pos = wcsstr(from, token.str());
		if (pos == nullptr) {
			DEBUG_CRASH(("Couldn't find the token in its own string."));
			continue;
		}

		Int len = token.getLength(); // need to get the length of the original word, not the unhaxor'd word.
		from = pos + len;

		unHaxor(token);
		LangMapIter iter = m_wordList.find(token);
		if (iter != m_wordList.end()) {
			DEBUG_LOG(("Found word %ls in bad word list. Token was %ls\n", (*iter).first.str(), token.str()));
			for (Int i = 0; i < len; ++i) {
				*pos = L'*';
				++pos;
			}
		}
	}

	line.set(buf.get());
}

void LanguageFilter::unHaxor(UnicodeString &word) {
	Int len = word.getLength();
	UnicodeString newWord(L"");
	for (Int i = 0; i < len; ++i) {
		wchar_t c = word.getCharAt(i);
		if ((c == L'p') || (c == L'P')) {
			if (((i + 1) < len) && ((word.getCharAt(i+1) == L'h') || (word.getCharAt(i+1) == L'H'))) {
				newWord.concat(L'f');
				++i; // skip the h
			} else {
				// not a problem at all.
				newWord.concat(c);
			}
		} else if (c == L'1') {
			newWord.concat(L'l');
		} else if (c == L'3') {
			newWord.concat(L'e');
		} else if (c == L'4') {
			newWord.concat(L'a');
		} else if (c == L'5') {
			newWord.concat(L's');
		} else if (c == L'6') {
			newWord.concat(L'b');
		} else if (c == L'7') {
			newWord.concat(L't');
		} else if (c == L'0') {
			newWord.concat(L'o');
		} else if (c == L'@') {
			newWord.concat(L'a');
		} else if (c == L'$') {
			newWord.concat(L's');
		} else if (c == L'+') {
			newWord.concat(L't');
		} else if (wcsrchr(ignoredChars, c) == nullptr) {
			newWord.concat(c);
		}
	}
	word.set(newWord);
}

// returning true means that there are more words in the file.
Bool LanguageFilter::readWord(File *file1, UnsignedShort *buf, Int capacity) {
	Int index = 0;
	Bool more = TRUE;

	for (;;) {
		UnsignedShort c = 0;
		if (file1->read(&c, sizeof(c)) != static_cast<Int>(sizeof(c)) || c == static_cast<UnsignedShort>(WEOF)) {
			more = FALSE;
			break;
		}
		if (c == L' ') {
			break;
		}
		if (index < capacity - 1) {
			buf[index++] = c;
		}
	}
	buf[index] = 0;
	return more;
}

LanguageFilter * createLanguageFilter() 
{
	return NEW LanguageFilter;
}
