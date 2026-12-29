/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixLocalFileSystem.h -- the local file system on top of std::filesystem and POSIX, the counterpart
// of Win32LocalFileSystem. Names are the engine's narrow paths ('\' or '/' between the parts, UTF-8);
// a name is opened as the file system knows it, with its letter case (see Engine/LocalFiles.h).
#pragma once

#ifndef POSIXLOCALFILESYSTEM_H
#define POSIXLOCALFILESYSTEM_H

#include "Common/LocalFileSystem.h"

class PosixLocalFileSystem : public LocalFileSystem
{
public:
	PosixLocalFileSystem();
	virtual ~PosixLocalFileSystem() override;

	virtual void init() override;
	virtual void reset() override;
	virtual void update() override;

	virtual File *openFile(const Char *filename, Int access = 0) override;
	virtual Bool doesFileExist(const Char *filename) const override;
	virtual void getFileListInDirectory(const AsciiString &currentDirectory, const AsciiString &originalDirectory, const AsciiString &searchName, FilenameList &filenameList, Bool searchSubdirectories) const override;
	virtual Bool getFileInfo(const AsciiString &filename, FileInfo *fileInfo) const override;
	virtual Bool createDirectory(AsciiString directory) override;
};

#endif // POSIXLOCALFILESYSTEM_H
