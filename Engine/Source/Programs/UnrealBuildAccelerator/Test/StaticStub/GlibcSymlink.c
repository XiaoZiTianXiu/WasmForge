// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Statically linked glibc probe for symlink creation, readback and output publication.
#if defined(UBA_TEST_GLIBC_SYMLINK)
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if !defined(__GLIBC__) || !defined(__linux__) || !defined(__x86_64__)
#error This probe requires Linux/amd64 glibc
#endif

static int checks, failures;

static void CheckReadlink(int at, int fd, const char* path, const char* target, int expectedError, int nullBuffer)
{
	const size_t sizes[] = {0, 1, 4, 1024};
	for (unsigned i = 0; i != sizeof(sizes) / sizeof(sizes[0]); ++i)
	{
		char buffer[1026];
		memset(buffer, 'Z', sizeof(buffer));
		char* output = nullBuffer ? NULL : buffer + 1;
		errno = 0;
		ssize_t result = at ? readlinkat(fd, path, output, sizes[i]) : readlink(path, output, sizes[i]);
		int error = errno;
		int wantError = sizes[i] ? expectedError : EINVAL;
		size_t count = wantError ? 0 : strlen(target);
		if (count > sizes[i]) count = sizes[i];
		int ok = result == (wantError ? -1 : (ssize_t)count) && (!wantError || error == wantError);
		ok = ok && buffer[0] == 'Z' && memcmp(buffer + 1, target, count) == 0;
		for (size_t j = count + 1; j != sizeof(buffer); ++j) ok = ok && buffer[j] == 'Z';
		++checks;
		if (!ok)
		{
			printf("FAIL %s fd=%d path=%s size=%zu: result=%zd errno=%d expected=%d target=%s\n",
				at ? "readlinkat" : "readlink", fd, path ? path : "(null)", sizes[i], result, error, wantError, target);
			++failures;
		}
	}
}

int main(int argc, char** argv)
{
	if (argc != 3) return 2; // API (symlink/symlinkat), original working directory
	int at = strcmp(argv[1], "symlinkat") == 0;
	int dirfd = open("dir", O_RDONLY | O_DIRECTORY);
	int filefd = open("file", O_RDONLY);
	if (dirfd < 0 || filefd < 0) return 3;
	char absoluteTarget[4096], absolutePath[4096], longTarget[608];
	if (snprintf(absoluteTarget, sizeof(absoluteTarget), "%s/file", argv[2]) >= (int)sizeof(absoluteTarget) ||
		snprintf(absolutePath, sizeof(absolutePath), "%s/absolute-path", argv[2]) >= (int)sizeof(absolutePath)) return 4;
	for (int i = 0; i != 120; ++i) memcpy(longTarget + i * 5, "part/", 5);
	memcpy(longTarget + 600, "missing", 8);
	CheckReadlink(at, AT_FDCWD, "alias", "dir", 0, 0);
	CheckReadlink(at, AT_FDCWD, "dangling", "missing", 0, 0);
	CheckReadlink(at, AT_FDCWD, "file", "", EINVAL, 0);
	CheckReadlink(at, AT_FDCWD, "dir", "", EINVAL, 0);
	CheckReadlink(at, AT_FDCWD, "missing", "", ENOENT, 0);
	CheckReadlink(at, AT_FDCWD, "", "", ENOENT, 0);
	CheckReadlink(at, AT_FDCWD, NULL, "", EFAULT, 0);
	CheckReadlink(at, AT_FDCWD, "alias", "", EFAULT, 1);
	CheckReadlink(at, AT_FDCWD, "file", "", EINVAL, 1);
	CheckReadlink(at, AT_FDCWD, "missing", "", ENOENT, 1);
	CheckReadlink(at, AT_FDCWD, "/proc/self/exe", argv[0], 0, 0);
	CheckReadlink(at, AT_FDCWD, "/proc/self/cwd", argv[2], 0, 0);
	char procPath[64], dirPath[4096];
	snprintf(procPath, sizeof(procPath), "/proc/self/fd/%d", filefd);
	CheckReadlink(at, AT_FDCWD, procPath, absoluteTarget, 0, 0);
	snprintf(procPath, sizeof(procPath), "/proc/self/fd/%d", dirfd);
	if (snprintf(dirPath, sizeof(dirPath), "%s/dir", argv[2]) >= (int)sizeof(dirPath)) return 4;
	CheckReadlink(at, AT_FDCWD, procPath, dirPath, 0, 0);
	if (at)
	{
		CheckReadlink(at, dirfd, "../dangling", "missing", 0, 0);
		CheckReadlink(at, -1, "dangling", "", EBADF, 0);
		CheckReadlink(at, filefd, "child", "", ENOTDIR, 0);
		CheckReadlink(at, filefd, "", "", ENOENT, 0);
		CheckReadlink(at, -1, absoluteTarget, "", EINVAL, 0);
	}
	struct TestCase
	{
		const char* name;
		const char* target;
		const char* path;
		int fd, error, readThrough;
	} cases[] = {
		{"relative", "file", "relative", AT_FDCWD, 0, 1},
		{"absolute-target", absoluteTarget, "absolute", AT_FDCWD, 0, 1},
		{"dangling", "missing", "new-dangling", AT_FDCWD, 0, 0},
		{"parent", "../file", "alias/parent", AT_FDCWD, 0, 1},
		{"long-target", longTarget, "long", AT_FDCWD, 0, 0},
		{"existing-file", "missing", "file", AT_FDCWD, EEXIST, 0},
		{"existing-link", "missing", "alias", AT_FDCWD, EEXIST, 0},
		{"existing-dangling", "file", "dangling", AT_FDCWD, EEXIST, 0},
		{"missing-parent", "file", "missing/new", AT_FDCWD, ENOENT, 0},
		{"file-parent", "file", "file/new", AT_FDCWD, ENOTDIR, 0},
		{"empty-target", "", "empty-target", AT_FDCWD, ENOENT, 0},
		{"empty-path", "file", "", AT_FDCWD, ENOENT, 0},
		{"null-target", NULL, "null-target", AT_FDCWD, EFAULT, 0},
		{"null-path", "file", NULL, AT_FDCWD, EFAULT, 0},
		{"dirfd", "../file", "dirfd", dirfd, 0, 1},
		{"invalid-fd", "file", "new", -1, EBADF, 0},
		{"file-fd", "file", "new", filefd, ENOTDIR, 0},
		{"absolute-ignores-fd", "file", absolutePath, -1, 0, 1},
	};
	for (unsigned i = 0; i != sizeof(cases) / sizeof(cases[0]); ++i)
	{
		const struct TestCase* tc = &cases[i];
		if (!at && tc->fd != AT_FDCWD) continue;
		errno = 0;
		int rc = at ? symlinkat(tc->target, tc->fd, tc->path) : symlink(tc->target, tc->path);
		int error = errno;
		++checks;
		if (rc != (tc->error ? -1 : 0) || (tc->error && error != tc->error))
		{
			printf("FAIL %s %s: rc=%d errno=%d expected=%d\n", argv[1], tc->name, rc, error, tc->error);
			++failures;
		}
		if (rc != 0 || tc->error) continue;
		CheckReadlink(at, tc->fd, tc->path, tc->target, 0, 0);
		if (!tc->readThrough) continue;
		const char* path = tc->fd == dirfd ? "dir/dirfd" : tc->path;
		struct stat st;
		++checks;
		if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size != 7)
		{
			printf("FAIL %s %s: followed stat\n", argv[1], tc->name);
			++failures;
		}
		int fd = open(path, O_RDONLY);
		char data[8] = {0};
		++checks;
		if (fd < 0 || read(fd, data, sizeof(data)) != 7 || memcmp(data, "payload", 7) != 0)
		{
			printf("FAIL %s %s: read-through\n", argv[1], tc->name);
			++failures;
		}
		if (fd >= 0) close(fd);
	}
	close(filefd);
	close(dirfd);
	if (failures) return 1;
	printf("PASS static glibc %s: %d checks\n", argv[1], checks);
	return 0;
}
#endif
