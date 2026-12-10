// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Posix file descriptor primitives shared by the native linux/mac build and by the linux side of UbaWine.dll.so,
// so the mechanics (EINTR retry, short writes, fallocate fallback) live in one place. Each returns 0 or an errno
// and leaves error reporting to the caller. No logging and no allocation.

#include "UbaBase.h"

#if !PLATFORM_WINDOWS && !UBA_STUB_BUILD

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace uba
{
	inline int Fd_Read(int fd, void* buffer, u32 size, u32& outRead)
	{
		ssize_t res;
		while ((res = read(fd, buffer, size)) == -1 && errno == EINTR) {}
		if (res == -1)
		{
			outRead = 0;
			return errno;
		}
		outRead = u32(res);
		return 0;
	}

	// Writes the whole buffer, continuing after short writes. outWritten is what was written before a failure
	inline int Fd_Write(int fd, const void* buffer, u64 size, u64& outWritten)
	{
		u64 written = 0;
		while (written < size)
		{
			ssize_t res = write(fd, (const u8*)buffer + written, size - written);
			if (res == -1)
			{
				int error = errno;
				if (error == EINTR)
					continue;
				outWritten = written;
				return error;
			}
			written += u64(res);
		}
		outWritten = written;
		return 0;
	}

	inline int Fd_Seek(int fd, u64 position)
	{
		return lseek(fd, off_t(position), SEEK_SET) == -1 ? errno : 0;
	}

	inline int Fd_Truncate(int fd, u64 size)
	{
		int res;
		while ((res = ftruncate(fd, off_t(size))) == -1 && errno == EINTR) {}
		return res == -1 ? errno : 0;
	}

	#if PLATFORM_LINUX
	// Reserves disk blocks for [offset, offset + size) so a full filesystem fails here with ENOSPC instead of as a SIGBUS
	// when the range is later written through a mapping. Extent reservation only, nothing is zeroed and a larger file is
	// never shrunk. Raw fallocate (not posix_fallocate) so filesystems without support don't get glibc's write-a-byte-per-block
	// emulation. On those, growSparse extends a smaller file to offset + size (file position untouched), otherwise nothing is done
	inline int Fd_Reserve(int fd, u64 offset, u64 size, bool growSparse)
	{
		int res;
		while ((res = fallocate(fd, 0, off_t(offset), off_t(size))) == -1 && errno == EINTR) {}
		if (res == 0)
			return 0;
		int error = errno;
		if (error != EOPNOTSUPP && error != ENOSYS)
			return error;
		if (!growSparse)
			return 0;
		struct stat st;
		if (fstat(fd, &st) == -1)
			return errno;
		if (u64(st.st_size) >= offset + size)
			return 0;
		return Fd_Truncate(fd, offset + size);
	}
	#endif
}

#endif // !PLATFORM_WINDOWS && !UBA_STUB_BUILD
