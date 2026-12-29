/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixLocalFile.h -- a loose file as the local file system of the POSIX platform hands it out. The
// reading and writing is LocalFile's (file descriptors); this class only gives it a memory pool.
#pragma once

#ifndef POSIXLOCALFILE_H
#define POSIXLOCALFILE_H

#include "Common/LocalFile.h"

class PosixLocalFile : public LocalFile
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(PosixLocalFile, "PosixLocalFile")

public:
	PosixLocalFile();
	//virtual ~PosixLocalFile();
};

#endif // POSIXLOCALFILE_H
