// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Linux side of the direct file system access used by the windows build of uba when running under wine.
// Answers metadata queries straight from the linux file system instead of going through wine's ntdll
// and wineserver. Every result must be identical to what wine would report, so anything that can't be
// answered exactly (path not in exact case, symlinks, odd names etc) returns WineFsResult_Fallback and
// the caller uses the regular win32 path instead.

#define PLATFORM_WINDOWS 0
#define PLATFORM_MAC 0
#define PLATFORM_LINUX 1

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <stdio.h>
#include <sys/xattr.h>
#include <unistd.h>
#include "../Core/Public/UbaBase.h"
#include "../Core/Public/UbaFilePosix.h"
#include "../Common/Public/UbaWineFileSystemAbi.h"
#include "UbaWineWin32Defs.h"

namespace uba
{
	using namespace win32;

	u32 GetLastError(); // UbaWineLinux.cpp

	constexpr u64 SecondsFrom1601To1970 = 11644473600ull;

	static thread_local u32 t_fallbackReason;

	static u32 Fallback(u32 reason)
	{
		t_fallbackReason = reason;
		return WineFsResult_Fallback;
	}

	static bool Fail(u32 reason)
	{
		t_fallbackReason = reason;
		return false;
	}

	struct DrivePrefix
	{
		char* path = nullptr; // realpath of the drive root without trailing slash ("" for "/")
		u32 len = 0;
	};
	static DrivePrefix g_drives[26];
	static char g_dosDevicesDir[PATH_MAX]; // "<prefix>/dosdevices/", empty if unknown
	static thread_local u32 t_unmappedDriveResult; // Set by ToUnixPath for drives wine has no mapping for

	static bool IsInvalidNameChar(u32 c)
	{
		return c < 32 || c == '<' || c == '>' || c == ':' || c == '"' || c == '|' || c == '?' || c == '*' || c == '\\' || c == '/';
	}

	// Wine answers paths on a drive letter without mapping like a missing directory below an existing root:
	// one level below the root is ERROR_FILE_NOT_FOUND, the root and anything deeper ERROR_PATH_NOT_FOUND
	static bool SetUnmappedDriveResult(u32 letter, const u16* path, u32 len)
	{
		if (!g_dosDevicesDir[0])
			return false;
		u32 components = 0;
		for (u32 i = 2; i < len;)
		{
			while (i < len && (path[i] == '\\' || path[i] == '/'))
				++i;
			if (i == len)
				break;
			u16 last = 0;
			for (; i < len && path[i] != '\\' && path[i] != '/'; ++i)
			{
				if (IsInvalidNameChar(path[i]))
					return false;
				last = path[i];
			}
			if (last == '.' || last == ' ')
				return false;
			++components;
		}
		char device[PATH_MAX + 4];
		snprintf(device, sizeof(device), "%s%c:", g_dosDevicesDir, char(letter));
		struct stat st;
		if (lstat(device, &st) == 0 || errno != ENOENT) // Mapped since we started, leave it to wine
			return false;
		t_unmappedDriveResult = components == 1 ? WineFsResult_FileNotFound : WineFsResult_PathNotFound;
		return true;
	}

	struct DirState
	{
		DIR* dir;
		int fd;
		struct stat st;
		u32 pathLen;
		char path[PATH_MAX];
	};

	// Converts an absolute windows path ("X:\..", optionally prefixed with \\?\ or \??\) to a linux path.
	// Only paths that map 1:1 are accepted; everything else is left to wine
	static bool ToUnixPath(const u16* path, u32 len, char* out, u32 capacity, u32& outLen, u32* outRootLen = nullptr)
	{
		t_unmappedDriveResult = 0;
		if (len >= 4 && (path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '?') && path[2] == '?' && (path[3] == '\\' || path[3] == '/'))
		{
			path += 4;
			len -= 4;
		}
		if (len < 2 || path[1] != ':')
			return Fail(WineFsFallback_PathForm);
		u32 letter = path[0] | 0x20;
		if (letter < 'a' || letter > 'z')
			return Fail(WineFsFallback_PathForm);
		if (len == 2 || (path[2] != '\\' && path[2] != '/'))
			return Fail(WineFsFallback_PathForm); // Drive relative, "X:" alone is the current dir of the drive
		DrivePrefix& drive = g_drives[letter - 'a'];
		if (!drive.path)
		{
			SetUnmappedDriveResult(letter, path, len);
			return Fail(WineFsFallback_PathForm);
		}

		u32 pos = drive.len;
		if (pos + 2 > capacity)
			return Fail(WineFsFallback_PathForm);
		memcpy(out, drive.path, pos);
		if (outRootLen)
			*outRootLen = pos;

		u32 i = 2;
		while (i < len)
		{
			// Separator
			++i;
			if (i == len) // Trailing separator
				break;
			out[pos++] = '/';
			u32 charCount = 0;
			u16 last = 0;
			for (; i < len && path[i] != '\\' && path[i] != '/'; ++i)
			{
				u32 c = path[i];
				if (c >= 0xd800 && c <= 0xdbff)
				{
					if (i + 1 >= len || path[i + 1] < 0xdc00 || path[i + 1] > 0xdfff)
						return Fail(WineFsFallback_PathForm);
					c = 0x10000 + ((c - 0xd800) << 10) + (path[i + 1] - 0xdc00);
					++i;
				}
				else if (c >= 0xdc00 && c <= 0xdfff)
					return Fail(WineFsFallback_PathForm);
				else if (IsInvalidNameChar(c))
					return Fail(WineFsFallback_PathForm);
				if (pos + 5 > capacity)
					return Fail(WineFsFallback_PathForm);
				if (c < 0x80)
					out[pos++] = char(c);
				else if (c < 0x800)
				{
					out[pos++] = char(0xc0 | (c >> 6));
					out[pos++] = char(0x80 | (c & 0x3f));
				}
				else if (c < 0x10000)
				{
					out[pos++] = char(0xe0 | (c >> 12));
					out[pos++] = char(0x80 | ((c >> 6) & 0x3f));
					out[pos++] = char(0x80 | (c & 0x3f));
				}
				else
				{
					out[pos++] = char(0xf0 | (c >> 18));
					out[pos++] = char(0x80 | ((c >> 12) & 0x3f));
					out[pos++] = char(0x80 | ((c >> 6) & 0x3f));
					out[pos++] = char(0x80 | (c & 0x3f));
				}
				last = path[i];
				++charCount;
			}
			if (!charCount)
				return Fail(WineFsFallback_PathForm); // Empty component, windows would collapse it
			if (last == '.' || last == ' ')
				return Fail(WineFsFallback_PathForm); // Windows strips trailing dots and spaces, which also covers "." and ".."
		}
		if (pos == 0)
			out[pos++] = '/';
		out[pos] = 0;
		outLen = pos;
		return true;
	}

	// Converts a linux file name to utf-16. Names wine would have to mangle are rejected
	static bool ToWindowsName(const char* name, u16* out, u32 capacity, u32& outLen)
	{
		u32 pos = 0;
		for (const unsigned char* it = (const unsigned char*)name; *it;)
		{
			u32 c = *it;
			u32 extra;
			if (c < 0x80)
				extra = 0;
			else if ((c & 0xe0) == 0xc0)
			{
				c &= 0x1f;
				extra = 1;
			}
			else if ((c & 0xf0) == 0xe0)
			{
				c &= 0x0f;
				extra = 2;
			}
			else if ((c & 0xf8) == 0xf0)
			{
				c &= 0x07;
				extra = 3;
			}
			else
				return Fail(WineFsFallback_Name);
			++it;
			for (u32 j = 0; j != extra; ++j, ++it)
			{
				if ((*it & 0xc0) != 0x80)
					return Fail(WineFsFallback_Name);
				c = (c << 6) | (*it & 0x3f);
			}
			if ((extra == 1 && c < 0x80) || (extra == 2 && c < 0x800) || (extra == 3 && c < 0x10000) || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
				return Fail(WineFsFallback_Name); // Overlong or invalid
			if (IsInvalidNameChar(c))
				return Fail(WineFsFallback_Name);
			if (c >= 0x10000)
			{
				if (pos + 2 >= capacity)
					return Fail(WineFsFallback_Name);
				c -= 0x10000;
				out[pos++] = u16(0xd800 + (c >> 10));
				out[pos++] = u16(0xdc00 + (c & 0x3ff));
			}
			else
			{
				if (pos + 1 >= capacity)
					return Fail(WineFsFallback_Name);
				out[pos++] = u16(c);
			}
		}
		out[pos] = 0;
		outLen = pos;
		return true;
	}

	static u64 ToFileTime(const timespec& ts)
	{
		return (u64(ts.tv_sec) + SecondsFrom1601To1970) * 10'000'000ull + u64(ts.tv_nsec) / 100;
	}

	// Same as wine's get_file_info: attributes stored by wine in the user.DOSATTRIB xattr replace the dot file rule,
	// and files with a wine reparse point are left to wine. One llistxattr instead of wine's two getxattr in the common case
	static bool GetXattrAttributes(u32& outAttributes, const char* path, int fd, const char* name)
	{
		char list[256];
		ssize_t listLen = fd != -1 ? flistxattr(fd, list, sizeof(list)) : llistxattr(path, list, sizeof(list));
		if (listLen == -1 && errno == ERANGE)
			return Fail(WineFsFallback_Xattr);
		bool hasDosAttrib = false;
		for (ssize_t i = 0; i < listLen; i += strlen(list + i) + 1)
		{
			if (!strcmp(list + i, "user.WINEREPARSE"))
				return Fail(WineFsFallback_Xattr);
			if (!strcmp(list + i, "user.DOSATTRIB"))
				hasDosAttrib = true;
		}
		if (!hasDosAttrib)
		{
			if (name && name[0] == '.' && name[1] && (name[1] != '.' || name[2])) // Wine hides dot files unless ShowDotFiles is set
				outAttributes |= FileAttributeHidden;
			return true;
		}
		char data[65];
		ssize_t len = fd != -1 ? fgetxattr(fd, "user.DOSATTRIB", data, sizeof(data) - 1) : lgetxattr(path, "user.DOSATTRIB", data, sizeof(data) - 1);
		if (len <= 2 || data[0] != '0' || data[1] != 'x') // Same as wine's parse_samba_dos_attrib_data
			return true;
		data[len] = 0;
		char* end;
		long value = strtol(data, &end, 16);
		if (!*end)
			outAttributes |= u32(value) & (FileAttributeHidden | FileAttributeSystem);
		return true;
	}

	// Returns false for anything wine would not report as a plain file or directory.
	// Wine reports directories on another device than their parent (mount points) and roots as reparse points
	static bool FillStat(WineFsStat& out, const struct stat& st, const char* name, const char* fullPath, bool isMountPoint, int fd = -1)
	{
		bool isDir = S_ISDIR(st.st_mode);
		if (!isDir && !S_ISREG(st.st_mode))
			return Fail(S_ISLNK(st.st_mode) ? WineFsFallback_Symlink : WineFsFallback_SpecialFile);
		u32 attributes = isDir ? FileAttributeDirectory : FileAttributeArchive;
		if (!(st.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)))
			attributes |= FileAttributeReadOnly;
		if (isMountPoint)
			attributes |= FileAttributeReparsePoint;
		if (!GetXattrAttributes(attributes, fullPath, fd, name))
			return false;
		out.lastWriteTime = ToFileTime(st.st_mtim);
		out.size = isDir ? 0 : u64(st.st_size);
		out.index = u64(st.st_ino);
		out.device = u64(st.st_dev);
		out.attributes = attributes;
		out.reserved = 0;
		return true;
	}

	static const char* GetFileName(const char* path, u32 pathLen)
	{
		const char* name = path + pathLen;
		while (name > path && name[-1] != '/')
			--name;
		return name;
	}

	static bool IsMountPoint(const char* path, u32 pathLen, const struct stat& st)
	{
		if (!S_ISDIR(st.st_mode))
			return false;
		char parentPath[PATH_MAX];
		if (pathLen + 4 > sizeof(parentPath))
			return false;
		memcpy(parentPath, path, pathLen);
		memcpy(parentPath + pathLen, "/..", 4);
		struct stat parentSt;
		if (stat(parentPath, &parentSt) != 0)
			return false;
		return st.st_dev != parentSt.st_dev || st.st_ino == parentSt.st_ino;
	}

	////////////////////////////////////////////////////////////////////////////////////////////
	// Case insensitive path resolution, same as wine's lookup: a component that does not exist in exact case is
	// looked for in its parent directory ignoring case. Unlike wine, resolved directories are cached

	struct DirCacheEntry
	{
		u64 hash;
		char* lowerPath; // Key, lowercased
		char* realPath; // Same length as the key
		u32 len;
	};
	constexpr u32 DirCacheCapacity = 64*1024; // Power of two. Cleared when it fills up
	static DirCacheEntry g_dirCache[DirCacheCapacity];
	static u32 g_dirCacheCount;
	static pthread_mutex_t g_dirCacheLock = PTHREAD_MUTEX_INITIALIZER;

	constexpr u64 HashSeed = 14695981039346656037ull;
	static u64 HashAppend(u64 hash, char c) { return (hash ^ u8(c)) * 1099511628211ull; }
	static u64 HashFinal(u64 hash) { return hash | 1; } // 0 means empty slot

	static u64 HashPath(const char* str, u32 len)
	{
		u64 hash = HashSeed;
		for (u32 i = 0; i != len; ++i)
			hash = HashAppend(hash, str[i]);
		return HashFinal(hash);
	}

	static bool DirCacheLookup(const char* lowerPath, u32 len, u64 hash, char* outRealPath)
	{
		pthread_mutex_lock(&g_dirCacheLock);
		bool found = false;
		for (u32 i = u32(hash) & (DirCacheCapacity - 1);; i = (i + 1) & (DirCacheCapacity - 1))
		{
			DirCacheEntry& e = g_dirCache[i];
			if (!e.hash)
				break;
			if (e.hash == hash && e.len == len && !memcmp(e.lowerPath, lowerPath, len))
			{
				memcpy(outRealPath, e.realPath, len);
				found = true;
				break;
			}
		}
		pthread_mutex_unlock(&g_dirCacheLock);
		return found;
	}

	static void DirCacheClearNoLock()
	{
		for (DirCacheEntry& e : g_dirCache)
		{
			free(e.lowerPath);
			e = {};
		}
		g_dirCacheCount = 0;
	}

	static void DirCacheInsert(const char* lowerPath, const char* realPath, u32 len)
	{
		u64 hash = HashPath(lowerPath, len);
		char* memory = (char*)malloc(len * 2);
		if (!memory)
			return;
		memcpy(memory, lowerPath, len);
		memcpy(memory + len, realPath, len);
		pthread_mutex_lock(&g_dirCacheLock);
		if (g_dirCacheCount * 4 >= DirCacheCapacity * 3)
			DirCacheClearNoLock();
		for (u32 i = u32(hash) & (DirCacheCapacity - 1);; i = (i + 1) & (DirCacheCapacity - 1))
		{
			DirCacheEntry& e = g_dirCache[i];
			if (e.hash == hash && e.len == len && !memcmp(e.lowerPath, lowerPath, len))
			{
				free(memory); // Inserted by another thread, same result
				break;
			}
			if (e.hash)
				continue;
			e.hash = hash;
			e.lowerPath = memory;
			e.realPath = memory + len;
			e.len = len;
			++g_dirCacheCount;
			break;
		}
		pthread_mutex_unlock(&g_dirCacheLock);
	}

	static void DirCacheClear() // When a cached directory turned out to be stale
	{
		pthread_mutex_lock(&g_dirCacheLock);
		DirCacheClearNoLock();
		pthread_mutex_unlock(&g_dirCacheLock);
	}

	// Number of matches of name in dir ignoring ascii case. -1 if it can't be decided like wine would (several
	// matches, or an entry with non ascii characters that unicode case folding might match), -2 if dir is gone
	static int FindCaseInsensitive(const char* dirPath, const char* name, u32 nameLen, char* outMatch)
	{
		DIR* dir = opendir(dirPath[0] ? dirPath : "/");
		if (!dir)
			return (errno == ENOENT || errno == ENOTDIR) ? -2 : -1;
		int matches = 0;
		while (dirent* entry = readdir(dir))
		{
			const char* entryName = entry->d_name;
			u32 entryLen = 0;
			u32 codePoints = 0;
			bool ascii = true;
			for (const char* c = entryName; *c; ++c, ++entryLen)
			{
				if ((*c & 0xc0) != 0x80)
					++codePoints;
				ascii &= (unsigned char)*c < 0x80;
			}
			if (entryLen == nameLen && strncasecmp(entryName, name, nameLen) == 0)
			{
				if (++matches > 1)
					break;
				memcpy(outMatch, entryName, nameLen);
			}
			else if (!ascii && codePoints == nameLen)
			{
				matches = 2; // Unicode case folding might match, leave it to wine
				break;
			}
		}
		closedir(dir);
		return matches > 1 ? -1 : matches;
	}

	enum ResolveResult
	{
		Resolve_Exists, // Every component exists, path now has the real casing
		Resolve_LastMissing, // Parent directories exist (path has their real casing), the last component does not exist in any casing
		Resolve_PathMissing, // A parent directory does not exist in any casing
		Resolve_Unsupported, // Needs wine (t_fallbackReason is set)
		Resolve_Stale, // A cached directory does not exist anymore
	};

	static ResolveResult ResolveCase(char* path, u32 len, u32 rootLen, bool useCache)
	{
		// Lowercase key and the hash of every directory prefix, in one pass
		char lower[PATH_MAX];
		u64 prefixHashes[PATH_MAX / 2];
		u32 prefixEnds[PATH_MAX / 2];
		u32 prefixCount = 0;
		u64 hash = HashSeed;
		for (u32 i = 0; i != len; ++i)
		{
			char c = (path[i] >= 'A' && path[i] <= 'Z') ? char(path[i] + 32) : path[i];
			if (c == '/' && i > rootLen)
			{
				prefixHashes[prefixCount] = HashFinal(hash);
				prefixEnds[prefixCount++] = i;
			}
			lower[i] = c;
			hash = HashAppend(hash, c);
		}

		u32 pos = rootLen;
		if (useCache)
		{
			for (u32 i = prefixCount; i--;)
			{
				if (DirCacheLookup(lower, prefixEnds[i], prefixHashes[i], path))
				{
					pos = prefixEnds[i];
					break;
				}
			}
		}

		struct stat st;
		while (pos < len)
		{
			u32 start = pos + 1;
			u32 end = start;
			while (end < len && path[end] != '/')
				++end;
			bool isLast = end == len;
			char saved = path[end];
			path[end] = 0;
			if (lstat(path, &st) != 0)
			{
				if (errno == ENOTDIR) // Parent was a cached directory that is a file now
				{
					path[end] = saved;
					return useCache ? Resolve_Stale : Resolve_PathMissing;
				}
				if (errno != ENOENT)
				{
					path[end] = saved;
					t_fallbackReason = WineFsFallback_Error;
					return Resolve_Unsupported;
				}
				for (u32 i = start; i != end; ++i)
					if ((unsigned char)path[i] >= 0x80)
					{
						path[end] = saved;
						t_fallbackReason = WineFsFallback_CaseVariant;
						return Resolve_Unsupported;
					}
				path[start - 1] = 0;
				char match[NAME_MAX + 1];
				int matches = FindCaseInsensitive(path, path + start, end - start, match);
				path[start - 1] = '/';
				if (matches == -2)
				{
					path[end] = saved;
					return useCache ? Resolve_Stale : Resolve_PathMissing;
				}
				if (matches < 0)
				{
					path[end] = saved;
					t_fallbackReason = WineFsFallback_CaseVariant;
					return Resolve_Unsupported;
				}
				if (matches == 0)
				{
					path[end] = saved;
					return isLast ? Resolve_LastMissing : Resolve_PathMissing;
				}
				memcpy(path + start, match, end - start);
				if (lstat(path, &st) != 0) // Removed after readdir
				{
					path[end] = saved;
					return isLast ? Resolve_LastMissing : Resolve_PathMissing;
				}
			}
			if (!isLast)
			{
				// Intermediate symlinks are followed, same as wine
				if (S_ISLNK(st.st_mode) && stat(path, &st) != 0)
				{
					path[end] = saved;
					return Resolve_PathMissing;
				}
				if (!S_ISDIR(st.st_mode))
				{
					path[end] = saved;
					return Resolve_PathMissing; // ERROR_PATH_NOT_FOUND, same as a file used as directory in wine
				}
			}
			path[end] = saved;
			if (!isLast && useCache)
				DirCacheInsert(lower, path, end);
			pos = end;
		}
		return Resolve_Exists;
	}

	// Called when an operation on the exact path failed with errno. Resolves the casing; returns WineFsResult_Success
	// if the operation should be retried on the updated path, otherwise the result to return
	static u32 ResolveAfterMiss(int error, char* path, u32 len, u32 rootLen, bool& inOutUseCache, bool lastMayBeMissing = false)
	{
		if (error != ENOENT && error != ENOTDIR)
			return Fallback(WineFsFallback_Error);
		ResolveResult res = ResolveCase(path, len, rootLen, inOutUseCache);
		if (res == Resolve_Stale)
		{
			DirCacheClear();
			inOutUseCache = false;
			res = ResolveCase(path, len, rootLen, false);
		}
		if (res == Resolve_Exists || (lastMayBeMissing && res == Resolve_LastMissing))
			return WineFsResult_Success;
		if (res == Resolve_Unsupported)
			return WineFsResult_Fallback;
		t_fallbackReason = WineFsFallback_None;
		return res == Resolve_LastMissing ? WineFsResult_FileNotFound : WineFsResult_PathNotFound;
	}

	// lstat on the path, resolving its casing like wine if needed. Returns Success, FileNotFound, PathNotFound or Fallback
	static u32 LstatResolved(char* path, u32 len, u32 rootLen, struct stat& st)
	{
		if (lstat(path, &st) == 0)
			return WineFsResult_Success;
		bool useCache = true;
		while (true)
		{
			u32 res = ResolveAfterMiss(errno, path, len, rootLen, useCache);
			if (res != WineFsResult_Success)
				return res;
			if (lstat(path, &st) == 0)
				return WineFsResult_Success;
			if (!useCache)
				return Fallback(WineFsFallback_Error);
			useCache = false;
			DirCacheClear();
		}
	}

	static u32 PathFailed() // When ToUnixPath failed
	{
		return t_unmappedDriveResult ? t_unmappedDriveResult : WineFsResult_Fallback;
	}

	static mode_t g_umask = 022; // Read in UnixFs_Init, umask() can only be queried by setting it which races with other threads

	u32 UnixFs_GetFallbackReason()
	{
		return t_fallbackReason;
	}

	void UnixFs_Init(char* const* drivePrefixes)
	{
		if (FILE* f = fopen("/proc/self/status", "re"))
		{
			char line[256];
			unsigned int mask;
			while (fgets(line, sizeof(line), f))
				if (sscanf(line, "Umask: %o", &mask) == 1)
				{
					g_umask = mode_t(mask);
					break;
				}
			fclose(f);
		}

		// Drive mappings live in <config dir>/dosdevices, where the config dir is WINEPREFIX or ~/.wine, same as wine
		g_dosDevicesDir[0] = 0;
		const char* prefix = getenv("WINEPREFIX");
		const char* home = getenv("HOME");
		if (prefix && *prefix)
			snprintf(g_dosDevicesDir, sizeof(g_dosDevicesDir), "%s/dosdevices/", prefix);
		else if (home && *home)
			snprintf(g_dosDevicesDir, sizeof(g_dosDevicesDir), "%s/.wine/dosdevices/", home);
		struct stat dosDevicesSt;
		if (g_dosDevicesDir[0] && (stat(g_dosDevicesDir, &dosDevicesSt) != 0 || !S_ISDIR(dosDevicesSt.st_mode)))
			g_dosDevicesDir[0] = 0;

		for (u32 i = 0; i != 26; ++i)
		{
			DrivePrefix& drive = g_drives[i];
			free(drive.path);
			drive = {};
			if (!drivePrefixes[i])
				continue;

			char* real = realpath(drivePrefixes[i], nullptr);
			if (!real)
				continue;
			u32 len = u32(strlen(real));
			if (len == 1 && real[0] == '/')
				len = 0;
			drive.path = real;
			drive.len = len;
		}
	}

	u32 UnixFs_Stat(const u16* path, u32 pathLen, u32 flags, WineFsStat& out)
	{
		char unixPath[PATH_MAX];
		u32 unixPathLen;
		u32 rootLen;
		if (!ToUnixPath(path, pathLen, unixPath, sizeof(unixPath), unixPathLen, &rootLen))
			return PathFailed();
		struct stat st;
		if (u32 res = LstatResolved(unixPath, unixPathLen, rootLen, st))
			return res;
		bool byHandle = (flags & WineFsStatFlag_Handle) != 0;
		const char* name = byHandle ? nullptr : GetFileName(unixPath, unixPathLen);
		if (!FillStat(out, st, name, unixPath, !byHandle && IsMountPoint(unixPath, unixPathLen, st)))
			return WineFsResult_Fallback;
		return WineFsResult_Success;
	}

	u32 UnixFs_OpenDir(const u16* path, u32 pathLen, u64& outDir, WineFsStat& outDirStat)
	{
		DirState* state = (DirState*)malloc(sizeof(DirState)); // malloc, not new: winegcc links with gcc, so there is no libstdc++ for operator new/delete
		if (!state)
			return Fallback(WineFsFallback_Error);
		u32 rootLen;
		if (!ToUnixPath(path, pathLen, state->path, sizeof(state->path) - 1, state->pathLen, &rootLen))
		{
			free(state);
			return PathFailed();
		}
		struct stat& st = state->st;
		if (u32 res = LstatResolved(state->path, state->pathLen, rootLen, st))
		{
			free(state);
			return res;
		}
		if (!S_ISDIR(st.st_mode) || !FillStat(outDirStat, st, nullptr, state->path, false)) // Same as GetFileInformationByHandle on the directory
		{
			u32 res = S_ISDIR(st.st_mode) ? WineFsResult_Fallback : Fallback(S_ISLNK(st.st_mode) ? WineFsFallback_Symlink : WineFsFallback_NotFoundExact); // Before free, st is in state
			free(state);
			return res;
		}
		state->fd = open(state->path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (state->fd == -1)
		{
			free(state);
			return Fallback(WineFsFallback_Error);
		}
		state->dir = fdopendir(state->fd);
		if (!state->dir)
		{
			close(state->fd);
			free(state);
			return Fallback(WineFsFallback_Error);
		}
		if (state->pathLen == 1) // "/"
			state->pathLen = 0;
		state->path[state->pathLen++] = '/';
		outDir = u64(state);
		return WineFsResult_Success;
	}

	u32 UnixFs_ReadDir(u64 dir, u8* buffer, u32 capacity, u32& outUsed)
	{
		DirState& state = *(DirState*)dir;
		u32 used = 0;
		while (true)
		{
			long pos = telldir(state.dir);
			errno = 0;
			dirent* entry = readdir(state.dir);
			if (!entry)
			{
				outUsed = used;
				return errno ? Fallback(WineFsFallback_Error) : WineFsResult_End;
			}
			const char* name = entry->d_name;
			if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))
				continue;

			u16 wideName[NAME_MAX + 1];
			u32 wideNameLen;
			if (!ToWindowsName(name, wideName, sizeof(wideName)/sizeof(u16), wideNameLen))
				return WineFsResult_Fallback;

			u32 entrySize = (u32(sizeof(WineFsDirEntry)) + (wideNameLen + 1) * 2 + 7) & ~7u;
			if (used + entrySize > capacity)
			{
				if (!used)
					return Fallback(WineFsFallback_Error);
				seekdir(state.dir, pos);
				outUsed = used;
				return WineFsResult_Success;
			}

			struct stat st;
			if (fstatat(state.fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
			{
				if (errno == ENOENT) // Deleted after readdir
					continue;
				return Fallback(WineFsFallback_Error);
			}

			u32 nameLen = u32(strlen(name));
			if (state.pathLen + nameLen >= sizeof(state.path))
				return Fallback(WineFsFallback_PathForm);
			memcpy(state.path + state.pathLen, name, nameLen + 1);

			bool isMountPoint = S_ISDIR(st.st_mode) && (st.st_dev != state.st.st_dev || st.st_ino == state.st.st_ino);
			WineFsStat fileStat;
			if (!FillStat(fileStat, st, name, state.path, isMountPoint))
				return WineFsResult_Fallback; // Symlinks and special files

			auto& out = *(WineFsDirEntry*)(buffer + used);
			out.lastWriteTime = fileStat.lastWriteTime;
			out.size = fileStat.size;
			out.index = st.st_dev != state.st.st_dev ? 0 : fileStat.index; // Same as wine's get_dir_data_entry, entries on another device get id 0
			out.attributes = fileStat.attributes;
			out.nameLen = u16(wideNameLen);
			out.entrySize = u16(entrySize);
			memcpy(&out + 1, wideName, (wideNameLen + 1) * 2);
			used += entrySize;
		}
	}

	void UnixFs_CloseDir(u64 dir)
	{
		DirState* state = (DirState*)dir;
		closedir(state->dir);
		free(state);
	}

	static u32 ErrnoToWin32(int e)
	{
		switch (e)
		{
			case 0: return ErrorSuccess;
			case ENOENT: return ErrorFileNotFound;
			case ENOTDIR: return ErrorPathNotFound;
			case EMFILE:
			case ENFILE: return ErrorTooManyOpenFiles;
			case EACCES:
			case EPERM:
			case EROFS:
			case EISDIR: return ErrorAccessDenied;
			case EBADF: return ErrorInvalidHandle;
			case EEXIST: return ErrorFileExists;
			case EINVAL: return ErrorInvalidParameter;
			case ENOSPC:
			case EDQUOT: return ErrorDiskFull;
			case EFBIG: return ErrorFileTooLarge;
			case EIO: return ErrorIoDevice;
			default: return ErrorGenFailure;
		}
	}

	static bool IsDotName(const char* name)
	{
		return name[0] == '.' && name[1] && (name[1] != '.' || name[2]);
	}

	// Same as what wine does for files it creates (fd_set_file_info): readonly clears the write bits, otherwise write
	// is granted where read is, and hidden/system are stored in the user.DOSATTRIB xattr. Dot files always get the xattr
	// so they are not reported as hidden
	static void SetCreatedFileInfo(int fd, u32 attributes, const char* name)
	{
		struct stat st;
		if (fstat(fd, &st) != 0)
			return;
		mode_t mode = st.st_mode;
		if (attributes & FileAttributeReadOnly)
			mode &= ~0222;
		else
			mode |= (0600 | ((mode & 044) >> 1)) & ~g_umask;
		if (mode != st.st_mode)
			fchmod(fd, mode & 07777);
		u32 dosAttributes = attributes & (FileAttributeHidden | FileAttributeSystem);
		if (dosAttributes || IsDotName(name))
		{
			char data[16];
			int len = snprintf(data, sizeof(data), "0x%x", dosAttributes);
			fsetxattr(fd, "user.DOSATTRIB", data, size_t(len), 0);
		}
	}

	// Wine would refuse to overwrite these, so they are left to it
	static bool CanReplaceExact(const char* unixPath, const struct stat& st, const char* name)
	{
		return S_ISREG(st.st_mode) && (st.st_mode & 0222) && !IsDotName(name) && lgetxattr(unixPath, "user.DOSATTRIB", nullptr, 0) < 0;
	}

	// For creates, renames and links: resolves the casing of the parent directories and of an existing target like wine.
	// Returns Success with outExists telling if the target (now in its real casing) exists, PathNotFound if a parent
	// directory is missing, or Fallback
	static u32 ResolveTarget(char* path, u32 len, u32 rootLen, struct stat& st, bool& outExists)
	{
		if (lstat(path, &st) == 0)
		{
			outExists = true;
			return WineFsResult_Success;
		}
		bool useCache = true;
		while (true)
		{
			u32 res = ResolveAfterMiss(errno, path, len, rootLen, useCache, true);
			if (res != WineFsResult_Success)
				return res;
			if (lstat(path, &st) == 0)
			{
				outExists = true;
				return WineFsResult_Success;
			}
			if (errno == ENOENT)
			{
				outExists = false;
				return WineFsResult_Success;
			}
			if (!useCache)
				return Fallback(WineFsFallback_Error);
			useCache = false;
			DirCacheClear();
		}
	}

	// open() on the path, resolving its casing like wine if needed. Non blocking so a fifo can't hang the open (rejected by the caller)
	static u32 OpenResolved(char* path, u32 len, u32 rootLen, int flags, int& outFd)
	{
		flags |= O_NONBLOCK;
		outFd = open(path, flags);
		bool useCache = true;
		for (u32 attempt = 0; outFd == -1; ++attempt)
		{
			if (errno == EISDIR)
				return Fallback(WineFsFallback_Directory); // Directory opened for write
			if (attempt == 2)
				return Fallback(WineFsFallback_Error);
			if (u32 res = ResolveAfterMiss(errno, path, len, rootLen, useCache))
				return res;
			outFd = open(path, flags);
			if (outFd == -1 && useCache) // Resolved through a stale cached directory
			{
				useCache = false;
				DirCacheClear();
			}
		}
		return WineFsResult_Success;
	}

	static u32 CreateUnnamed(char* unixPath, u32 unixPathLen, u32 rootLen, u32 flagsAndAttributes, int& outFd)
	{
		struct stat st;
		bool exists;
		if (u32 res = ResolveTarget(unixPath, unixPathLen, rootLen, st, exists))
			return res;
		const char* name = GetFileName(unixPath, unixPathLen);
		if (exists && !CanReplaceExact(unixPath, st, name))
			return Fallback(WineFsFallback_ProtectedTarget);

		char* nameStart = (char*)name;
		nameStart[-1] = 0;
		int fd = open(unixPath[0] ? unixPath : "/", O_TMPFILE | O_RDWR | O_CLOEXEC, 0666);
		nameStart[-1] = '/';
		if (fd == -1) // File systems without O_TMPFILE
			return Fallback(errno == EOPNOTSUPP || errno == EISDIR || errno == EINVAL ? WineFsFallback_Unnamed : WineFsFallback_Error);
		SetCreatedFileInfo(fd, flagsAndAttributes & FileAttributesMask, name);
		outFd = fd;
		return WineFsResult_Success;
	}

	u32 UnixFs_CreateFile(const u16* path, u32 pathLen, u32 desiredAccess, u32 shareMode, u32 createDisposition, u32 flagsAndAttributes, u32 createFlags, int& outFd)
	{
		if (desiredAccess & ~(GenericRead | GenericWrite | AccessDelete | AccessSynchronize | FileReadAttributes | FileWriteAttributes))
			return Fallback(WineFsFallback_Flags);
		if (!(createFlags & WineFsCreateFlag_IgnoreShareMode) && !(shareMode & FileShareRead))
			return Fallback(WineFsFallback_ShareMode);
		if (flagsAndAttributes & ~(FileAttributesMask | FileFlagBackupSemantics | FileFlagSequentialScan | FileFlagRandomAccess | FileFlagNoBuffering))
			return Fallback(WineFsFallback_Flags); // Overlapped, delete on close, write through, reparse points etc

		char unixPath[PATH_MAX];
		u32 unixPathLen;
		u32 rootLen;
		if (!ToUnixPath(path, pathLen, unixPath, sizeof(unixPath), unixPathLen, &rootLen))
			return PathFailed();

		bool write = (desiredAccess & GenericWrite) != 0;
		int flags = O_CLOEXEC | (write ? ((desiredAccess & GenericRead) ? O_RDWR : O_WRONLY) : O_RDONLY);

		if (createFlags & WineFsCreateFlag_Unnamed)
		{
			if (createDisposition != CreateAlways || !write)
				return Fallback(WineFsFallback_Disposition);
			return CreateUnnamed(unixPath, unixPathLen, rootLen, flagsAndAttributes, outFd);
		}

		int fd;
		if (createDisposition == OpenExisting)
		{
			if (u32 res = OpenResolved(unixPath, unixPathLen, rootLen, flags, fd))
				return res;
			// Directories need backup semantics in wine too. Files without write bits are readonly to wine, even for root
			struct stat st;
			bool statted = fstat(fd, &st) == 0;
			if (!statted || !(S_ISREG(st.st_mode) || (S_ISDIR(st.st_mode) && (flagsAndAttributes & FileFlagBackupSemantics))) || (write && !(st.st_mode & 0222)))
			{
				u32 reason = !statted ? WineFsFallback_Error : S_ISDIR(st.st_mode) ? WineFsFallback_Directory : S_ISREG(st.st_mode) ? WineFsFallback_ProtectedTarget : WineFsFallback_SpecialFile;
				close(fd);
				return Fallback(reason);
			}
		}
		else if (createDisposition == CreateAlways || createDisposition == CreateNew)
		{
			if (!write)
				return Fallback(WineFsFallback_Disposition);
			struct stat st;
			bool exists;
			if (u32 res = ResolveTarget(unixPath, unixPathLen, rootLen, st, exists))
				return res;
			const char* name = GetFileName(unixPath, unixPathLen);
			if (exists)
			{
				// Overwriting keeps wine's handling of hidden/system/readonly targets and existing dos attributes
				if (createDisposition == CreateNew)
					return Fallback(WineFsFallback_Disposition);
				if (!CanReplaceExact(unixPath, st, name))
					return Fallback(WineFsFallback_ProtectedTarget);
				fd = open(unixPath, flags | O_TRUNC);
				if (fd == -1)
					return Fallback(WineFsFallback_Error);
			}
			else
			{
				fd = open(unixPath, flags | O_CREAT | O_EXCL, 0666);
				if (fd == -1)
					return Fallback(WineFsFallback_Error);
				SetCreatedFileInfo(fd, flagsAndAttributes & FileAttributesMask, name);
			}
		}
		else
			return Fallback(WineFsFallback_Disposition);

		if (flagsAndAttributes & FileFlagSequentialScan)
			posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
		outFd = fd;
		return WineFsResult_Success;
	}

	// Gives a file from WineFsCreateFlag_Unnamed its name, replacing an existing file. Returns Fallback if the target
	// changed into something wine would not replace since the create, a win32 error on failure
	u32 UnixFs_LinkUnnamed(int fd, const u16* path, u32 pathLen)
	{
		char unixPath[PATH_MAX];
		u32 unixPathLen;
		u32 rootLen;
		if (!ToUnixPath(path, pathLen, unixPath, sizeof(unixPath) - 32, unixPathLen, &rootLen))
			return WineFsResult_Fallback;
		char fdPath[64];
		snprintf(fdPath, sizeof(fdPath), "/proc/self/fd/%i", fd);

		struct stat st;
		bool exists;
		if (u32 res = ResolveTarget(unixPath, unixPathLen, rootLen, st, exists))
			return res == WineFsResult_PathNotFound ? ErrorPathNotFound : res;
		if (!exists)
		{
			if (linkat(AT_FDCWD, fdPath, AT_FDCWD, unixPath, AT_SYMLINK_FOLLOW) == 0)
				return ErrorSuccess;
			if (errno != EEXIST)
				return ErrnoToWin32(errno);
			if (lstat(unixPath, &st) != 0)
				return ErrnoToWin32(errno);
		}
		if (!CanReplaceExact(unixPath, st, GetFileName(unixPath, unixPathLen)))
			return Fallback(WineFsFallback_ProtectedTarget);

		// Link to a temporary name next to the file and rename it over the existing one, which replaces it atomically
		static u32 counter;
		char tempPath[PATH_MAX];
		for (u32 i = 0;; ++i)
		{
			snprintf(tempPath, sizeof(tempPath), "%s.ubatmp%i_%u", unixPath, int(getpid()), __atomic_fetch_add(&counter, 1, __ATOMIC_RELAXED));
			if (linkat(AT_FDCWD, fdPath, AT_FDCWD, tempPath, AT_SYMLINK_FOLLOW) == 0)
				break;
			if (errno != EEXIST || i == 10)
				return ErrnoToWin32(errno);
		}
		if (rename(tempPath, unixPath) != 0)
		{
			u32 error = ErrnoToWin32(errno);
			unlink(tempPath);
			return error;
		}
		return ErrorSuccess;
	}

	// The linux FileMapping_* functions in UbaWineLinux.cpp report errno through uba::SetLastError, which in this dll is a
	// thread local shim. The windows side exports forward it to the real last error with this
	u32 UnixFs_LastErrorToWin32()
	{
		return ErrnoToWin32(int(GetLastError()));
	}

	u32 UnixFs_Read(int fd, void* buffer, u32 size, u32& outRead)
	{
		return ErrnoToWin32(Fd_Read(fd, buffer, size, outRead));
	}

	u32 UnixFs_Write(int fd, const void* buffer, u32 size, u32& outWritten)
	{
		u64 written;
		int error = Fd_Write(fd, buffer, size, written);
		outWritten = u32(written);
		return ErrnoToWin32(error);
	}

	u32 UnixFs_Seek(int fd, u64 position)
	{
		return ErrnoToWin32(Fd_Seek(fd, position));
	}

	u32 UnixFs_SetEndOfFile(int fd, u64 size)
	{
		return ErrnoToWin32(Fd_Truncate(fd, size));
	}

	u32 UnixFs_FStat(int fd, WineFsStat& out) // Same as GetFileInformationByHandle, so no dot file or mount point rules
	{
		struct stat st;
		if (fstat(fd, &st) != 0)
			return ErrnoToWin32(errno);
		if (!FillStat(out, st, nullptr, nullptr, false, fd))
			return ErrorGenFailure;
		return ErrorSuccess;
	}

	u32 UnixFs_SetLastWriteTime(int fd, u64 fileTime) // SetFileTime(handle, &time, nullptr, &time) leaves the access time
	{
		int64_t unixTime = int64_t(fileTime) - int64_t(SecondsFrom1601To1970) * 10'000'000; // Negative before 1970, same as wine
		int64_t rem = unixTime % 10'000'000;
		rem += rem < 0 ? 10'000'000 : 0;
		timespec times[2];
		times[0].tv_sec = 0;
		times[0].tv_nsec = UTIME_OMIT;
		times[1].tv_sec = time_t((unixTime - rem) / 10'000'000);
		times[1].tv_nsec = long(rem) * 100;
		return futimens(fd, times) == -1 ? ErrnoToWin32(errno) : ErrorSuccess;
	}

	u32 UnixFs_Close(int fd)
	{
		return close(fd) == -1 ? ErrnoToWin32(errno) : ErrorSuccess;
	}

	// MoveFileEx with MOVEFILE_REPLACE_EXISTING. Targets wine would refuse to replace are left to wine
	u32 UnixFs_MoveFile(const u16* from, u32 fromLen, const u16* to, u32 toLen)
	{
		char fromPath[PATH_MAX];
		char toPath[PATH_MAX];
		u32 fromPathLen;
		u32 toPathLen;
		u32 fromRootLen;
		u32 toRootLen;
		if (!ToUnixPath(from, fromLen, fromPath, sizeof(fromPath), fromPathLen, &fromRootLen) || !ToUnixPath(to, toLen, toPath, sizeof(toPath), toPathLen, &toRootLen))
			return WineFsResult_Fallback;
		struct stat st;
		if (u32 res = LstatResolved(fromPath, fromPathLen, fromRootLen, st))
			return res;
		if (!S_ISREG(st.st_mode))
			return Fallback(WineFsFallback_SpecialFile);
		bool exists;
		if (u32 res = ResolveTarget(toPath, toPathLen, toRootLen, st, exists))
			return res;
		if (exists && !CanReplaceExact(toPath, st, GetFileName(toPath, toPathLen)))
			return Fallback(WineFsFallback_ProtectedTarget);
		if (rename(fromPath, toPath) != 0) // EXDEV etc, wine copies
			return Fallback(errno == EXDEV ? WineFsFallback_CrossDevice : WineFsFallback_Error);
		return WineFsResult_Success;
	}

	// DeleteFile. Readonly files fail in wine, so they are left to it
	u32 UnixFs_DeleteFile(const u16* path, u32 pathLen)
	{
		char unixPath[PATH_MAX];
		u32 unixPathLen;
		u32 rootLen;
		if (!ToUnixPath(path, pathLen, unixPath, sizeof(unixPath), unixPathLen, &rootLen))
			return PathFailed();
		struct stat st;
		if (u32 res = LstatResolved(unixPath, unixPathLen, rootLen, st))
			return res;
		if (!S_ISREG(st.st_mode) || !(st.st_mode & 0222))
			return Fallback(WineFsFallback_ProtectedTarget);
		if (unlink(unixPath) != 0)
			return Fallback(WineFsFallback_Error);
		return WineFsResult_Success;
	}
}
