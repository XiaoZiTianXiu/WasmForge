// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaFile.h"
#include "UbaStringBuffer.h"

#if !PLATFORM_WINDOWS
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace uba
{
	// Keep this alive until all users of the selected root directory have shut down.
	class DirectoryPool
	{
	public:
		DirectoryPool() = default;
		DirectoryPool(const DirectoryPool&) = delete;
		DirectoryPool& operator=(const DirectoryPool&) = delete;

		~DirectoryPool()
		{
			#if PLATFORM_WINDOWS
			if (m_lock != INVALID_HANDLE_VALUE)
				::CloseHandle(m_lock);
			#else
			if (m_lock != -1)
				close(m_lock);
			#endif
		}

		bool Acquire(Logger& logger, const StringBufferBase& poolDir, StringBufferBase& rootDir)
		{
			// Leave room for the separator, a 64-bit slot number and the lock suffix.
			// DirectoryCache also uses a 512-character buffer for parent paths.
			if (poolDir.count + 32 >= rootDir.capacity || poolDir.count + 32 >= 512)
				return logger.Error(TC("-dirpool path is too long: %s"), poolDir.data);

			DirectoryCache directories;
			u32 poolAttributes = GetFileAttributesW(poolDir.data);
			if (poolAttributes == INVALID_FILE_ATTRIBUTES)
			{
				if (!directories.CreateDirectory(logger, poolDir.data))
					return false;
				poolAttributes = GetFileAttributesW(poolDir.data);
			}
			if (poolAttributes == INVALID_FILE_ATTRIBUTES || !IsDirectory(poolAttributes))
				return logger.Error(TC("Directory pool root is not a directory: %s"), poolDir.data);

			for (u64 slot = 0; ; ++slot)
			{
				rootDir.Clear().Append(poolDir).EnsureEndsWithSlash().AppendValue(slot);
				StringBuffer<> lockPath(rootDir);
				lockPath.Append(TCV(".lock"));

				// Locks live beside the data directories so -delete cannot unlink a
				// live lock. Never delete lock files: POSIX locks belong to the inode.
				#if PLATFORM_WINDOWS
				m_lock = ::CreateFileW(lockPath.data, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				if (m_lock == INVALID_HANDLE_VALUE)
				{
					u32 error = GetLastError();
					if (error == ERROR_SHARING_VIOLATION)
						continue;
					return logger.Error(TC("Failed to claim directory pool lock %s (%s)"), lockPath.data, LastErrorToText(error).data);
				}
				#else
				int fd;
				do { fd = open(lockPath.data, O_RDWR | O_CREAT | O_CLOEXEC, 0666); } while (fd == -1 && errno == EINTR);
				if (fd == -1)
					return logger.Error(TC("Failed to open directory pool lock %s (errno %d)"), lockPath.data, errno);
				int result;
				do { result = flock(fd, LOCK_EX | LOCK_NB); } while (result == -1 && errno == EINTR);
				if (result == -1)
				{
					int error = errno;
					close(fd);
					if (error == EWOULDBLOCK || error == EAGAIN)
						continue;
					return logger.Error(TC("Failed to claim directory pool lock %s (errno %d)"), lockPath.data, error);
				}
				m_lock = fd;
				#endif

				if (!directories.CreateDirectory(logger, rootDir.data))
					return false;
				u32 attributes = GetFileAttributesW(rootDir.data);
				if (attributes == INVALID_FILE_ATTRIBUTES || !IsDirectory(attributes))
					return logger.Error(TC("Directory pool slot is not a directory: %s"), rootDir.data);
				logger.Info(TC("Using directory pool slot: %s"), rootDir.data);
				return true;
			}
		}

	private:
		#if PLATFORM_WINDOWS
		HANDLE m_lock = INVALID_HANDLE_VALUE;
		#else
		int m_lock = -1;
		#endif
	};
}
