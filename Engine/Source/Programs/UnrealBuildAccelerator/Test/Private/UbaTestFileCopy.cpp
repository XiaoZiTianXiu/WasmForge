// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaTest.h"
#include "UbaFile.h"
#if PLATFORM_LINUX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

UBA_DEFINE_TEST_GROUP(FileCopy, 50)

namespace uba
{
	#if PLATFORM_LINUX
	UBA_TEST(FileCopy, Sparse)
	{
		StringBuffer<> source(testRootDir);
		source.EnsureEndsWithSlash().Append(TCV("copy-sparse-source"));
		StringBuffer<> destination(testRootDir);
		destination.EnsureEndsWithSlash().Append(TCV("copy-sparse-destination"));
		unlink(source.data);
		unlink(destination.data);
		auto cleanup = MakeGuard([&]() { unlink(source.data); unlink(destination.data); });
		int fd = open(source.data, O_RDWR | O_CREAT | O_EXCL, 0640);
		CHECK_TRUE(fd >= 0);
		auto closeFile = MakeGuard([&]() { close(fd); });
		constexpr off_t size = 64 * 1024 * 1024;
		CHECK_TRUE(ftruncate(fd, size) == 0);
		CHECK_TRUE(pwrite(fd, "first", 5, 0) == 5);
		CHECK_TRUE(pwrite(fd, "last", 4, size - 4) == 4);
		CHECK_TRUE(CopyFileW(source.data, destination.data, true));
		CHECK_TRUE(!CopyFileW(source.data, destination.data, true));
		CHECK_TRUE(!CopyFileW(source.data, source.data, false));
		auto verify = [&](const char* path)
		{
			int copy = open(path, O_RDONLY);
			if (copy < 0) return false;
			auto closeCopy = MakeGuard([&]() { close(copy); });
			struct stat a, b;
			if (fstat(fd, &a) != 0 || fstat(copy, &b) != 0) return false;
			if (b.st_size != size || (b.st_mode & 0777) != (a.st_mode & 0777)) return false;
			char data[8] = {};
			if (pread(copy, data, 5, 0) != 5 || memcmp(data, "first", 5)) return false;
			if (pread(copy, data, 4, size - 4) != 4 || memcmp(data, "last", 4)) return false;
			if (pread(copy, data, 8, 1024 * 1024) != 8) return false;
			for (char c : data) if (c) return false;
			return b.st_blocks <= a.st_blocks + 128;
		};
		CHECK_TRUE(verify(destination.data));
		// tmpfs cannot reflink the source: exercise the sparse bounded-copy fallback.
		char tmp[] = "/dev/shm/uba-copy-XXXXXX";
		if (char* directory = mkdtemp(tmp))
		{
			StringBuffer<> fallback(directory);
			fallback.Append(TCV("/copy"));
			auto cleanupTmp = MakeGuard([&]() { unlink(fallback.data); rmdir(directory); });
			CHECK_TRUE(CopyFileW(source.data, fallback.data, true));
			CHECK_TRUE(verify(fallback.data));
		}
		else
			logger.Info(TC("No writable /dev/shm; cross-filesystem copy case skipped"));

		return true;
	}
	#endif
}
