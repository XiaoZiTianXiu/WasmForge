// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaPlatform.h"
#include "UbaStringBuffer.h"

namespace uba
{
	#if !defined(UBA_IS_DETOURED_INCLUDE)
	u32 GetLongPathNameW(const tchar* lpszShortPath, tchar* lpszLongPath, u32 cchBuffer);
	#define Local_GetLongPathNameW GetLongPathNameW
	#endif

	inline bool IsUncPath(const tchar* path) { return IsWindows ? (path[0] == '\\' && path[1] == '\\') : false; }
	inline bool IsUncPath(StringView path) { return path.count >= 2 && IsUncPath(path.data); }

	inline bool FixPath2(const tchar* fileName, u32 fileNameLen, const tchar* workingDir, u64 workingDirCharLen, tchar* buffer, u64 bufferCharCapacity, u32* outBufferCharLen)
	{
		UBA_ASSERT(fileName);
		UBA_ASSERTF(workingDir == nullptr || !*workingDir || workingDir[workingDirCharLen-1] == PathSeparator, TC("WorkingDir needs to end with path separator"));
		if (outBufferCharLen)
			*outBufferCharLen = 0;
		if (fileNameLen == ~0u)
			fileNameLen = TStrlen(fileName);
		if (bufferCharCapacity)
			buffer[0] = 0;
		if (!fileNameLen || bufferCharCapacity < 2)
			return false;
		buffer[1] = 0;

#if PLATFORM_WINDOWS

		const tchar* read = fileName;
		tchar* write = buffer;
		const tchar* writeEnd = buffer + bufferCharCapacity;
		auto TerminateAndFail = [&]() { *(write == writeEnd ? write - 1 : write) = 0; return false; };

		tchar lastLastChar = 0;
		tchar lastChar = 0;
		bool hasDotBeforeSlash = false;
		bool hasDotDot = false;
		bool seenNonBackslash = false;

		if (fileName[0] == '\"')
		{
			++read;
			--fileNameLen;
			if (!fileNameLen)
				return false;
		}

		StringBuffer<1024> fullName;
		while (true)
		{
			tchar temp[1024];
			if (read == fullName.data)
			{
				TStrcpy_s(temp, sizeof_array(temp), read);
				read = temp;
			}

			StringView sv(read, fileNameLen);
			u32 tildePos;
			if (!sv.Contains('~', &tildePos))
				break;
			
			// Since this might be a in memory file we can't use the actual full name, so let's find first slash after '~'
			StringView tilde = sv.Skip(tildePos);
			u32 backslashAfterTilde = tilde.count;
			bool hasBackslashAfterTilde = tilde.Contains('\\', &backslashAfterTilde);

			if (tildePos + backslashAfterTilde >= fullName.capacity)
				return false;
			fullName.Clear().Append(sv.data, tildePos + backslashAfterTilde);
			u32 len = Local_GetLongPathNameW(fullName.data, fullName.data, fullName.capacity);
			if (!len || len >= fullName.capacity)
				return false;
			fullName.count = len;
			if (hasBackslashAfterTilde)
			{
				if (len + tilde.count - backslashAfterTilde >= fullName.capacity)
					return false;
				fullName.Append(tilde.Skip(backslashAfterTilde));
			}
			read = fullName.data;
			fileNameLen = fullName.count;
		}

		bool hasDevicePrefix = false; // \\?\X:, \\.\X: and \??\X: are always absolute, X: is the volume
		if (read[0] == '\\')
		{
			const tchar* prevRead = read;
			if (fileNameLen >= 2 && read[1] == '\\')
			{
				if (fileNameLen >= 4 && read[2] == '?' && read[3] == '\\')
					read += 4;
				else if (fileNameLen >= 4 && read[2] == '.' && read[3] == '\\')
				{
					if (fileNameLen < 6 || read[5] != ':') // Non volume path.. keep prefix
					{
						UBA_ASSERT(false);
						*write++ = '\\';
						*write++ = '\\';
						*write++ = '.';
						*write++ = '\\';
					}
					read += 4;
				}
			}
			else if (fileNameLen >= 4 && read[1] == '?' && read[2] == '?' && read[3] == '\\')
			{
				read += 4;
				if (fileNameLen >= 7 && read[0] == 'U' && read[1] == 'N' && read[2] == 'C')
				{
					*write++ = '\\';
					read += 3;
				}
			}
			fileNameLen -= u32(read - prevRead);
			if (!fileNameLen)
				return TerminateAndFail();
			hasDevicePrefix = read != prevRead;
		}

		bool isAbsolute = false;

		const tchar* readEnd = read + fileNameLen;
		while (read < readEnd)
		{
			tchar c = *read++;
			if (!c)
				break;

			if (c == '/')
				c = '\\';
			else if (c == '\"')
				break;
			else if (c == '.' && lastChar == '.')
				hasDotDot = true;
			else if (c == ':')
			{
				if ((write - buffer) != 1) // colon must be on position 1
					return TerminateAndFail();
				isAbsolute = true;
			}
			if (c == '\\')
			{
				if (lastChar == '.')
					hasDotBeforeSlash = true;
				if (lastChar == '\\' && seenNonBackslash)
					continue;
			}
			else
			{
				seenNonBackslash = true;
			}
			if (write == writeEnd)
				return TerminateAndFail();
			*write++ = c;
			lastLastChar = lastChar;
			lastChar = c;
		}

		bool isRooted = write != buffer && buffer[0] == '\\'; // \foo is relative to the root of the working dir
		bool isDriveRelative = isAbsolute && !hasDevicePrefix && (write - buffer == 2 || buffer[2] != '\\'); // X:, X:. and X:foo are relative to the current dir of drive X

		if (lastChar == '.' && lastLastChar == '\\') // Fix path <path>\.
			write -= 2;

		if (lastChar == '\\')
			--write;
		if (write == writeEnd)
			return TerminateAndFail();
		*write = 0;

		u64 charLen = u64(write - buffer + 1);
		bool startsWithDoubleBackslash = false;

		if (lastChar == '.' && lastLastChar == 0) // Sometimes path is '.'
		{
			UBA_ASSERTF(workingDir && *workingDir, TC("Working dir is null or empty"));
			if (!workingDir || !*workingDir || workingDirCharLen > bufferCharCapacity)
				return false;
			memcpy(buffer, workingDir, workingDirCharLen*sizeof(tchar));
			buffer[workingDirCharLen - 1] = 0;
			charLen = workingDirCharLen;
		}
		else if (IsUncPath(buffer)) // Network path, or pipe or something
		{
			startsWithDoubleBackslash = true;
		}
		else if (!isAbsolute) // If not absolute, add current dir
		{
			bool hasWorkDir = workingDir && *workingDir;
			UBA_ASSERTF(hasWorkDir, TC("No working dir provided but path is relative (%s)"), buffer);
			if (!hasWorkDir)
				return false;

			tchar* copyFrom = buffer;
			u64 prefixLen = workingDirCharLen;
			if (isRooted) // Only keep the root of the working dir (X:\ or \\server\share\)
			{
				if (copyFrom[0] == '\\')
				{
					++copyFrom;
					--charLen;
				}
				if (workingDirCharLen >= 3 && workingDir[1] == ':')
					prefixLen = 3;
				else if (IsUncPath(workingDir))
				{
					u32 separatorCount = 0;
					for (u64 i = 2; i != workingDirCharLen; ++i)
						if (workingDir[i] == '\\' && ++separatorCount == 2)
						{
							prefixLen = i + 1;
							break;
						}
				}
			}

			tchar temp2[1024];
			if (prefixLen + charLen > sizeof_array(temp2) || prefixLen + charLen > bufferCharCapacity)
				return false;
			memcpy(temp2, workingDir, prefixLen*sizeof(tchar));
			memcpy(temp2 + prefixLen, copyFrom, charLen*sizeof(tchar));
			charLen += prefixLen;
			memcpy(buffer, temp2, charLen*sizeof(tchar));
			startsWithDoubleBackslash = IsUncPath(buffer);
		}
		else if (isDriveRelative) // X:rest expands to <working dir>rest if working dir is on drive X, otherwise X:\rest
		{
			tchar temp2[1024];
			u64 prefixLen = 3;
			bool useWorkingDir = workingDir && workingDirCharLen >= 3 && workingDir[1] == ':' && ToLower(workingDir[0]) == ToLower(buffer[0]);
			if (useWorkingDir)
				prefixLen = workingDirCharLen;
			if (prefixLen + charLen - 2 > sizeof_array(temp2) || prefixLen + charLen - 2 > bufferCharCapacity)
				return false;
			if (useWorkingDir)
			{
				memcpy(temp2, workingDir, workingDirCharLen*sizeof(tchar));
			}
			else
			{
				temp2[0] = buffer[0];
				temp2[1] = ':';
				temp2[2] = '\\';
			}
			memcpy(temp2 + prefixLen, buffer + 2, (charLen - 2)*sizeof(tchar));
			charLen += prefixLen - 2;
			memcpy(buffer, temp2, charLen*sizeof(tchar));
			if (buffer[charLen - 2] == '.') // X:. becomes <dir>\. which needs the clean up below
				hasDotBeforeSlash = true;
		}

		if (hasDotDot || hasDotBeforeSlash) // Clean up \..\ and such
		{
			write = buffer;
			if (startsWithDoubleBackslash)
				write += 2;
			read = write;

			tchar* folders[128];
			u32 folderCount = 0;

			tchar lastLastLastChar = 0;
			lastLastChar = 0;
			lastChar = 0;
			while (true)
			{
				tchar c = *read;

				if (c == '\\' || c == 0)
				{
					if (lastChar == '.' && lastLastChar == '.' && lastLastLastChar == '\\')
					{
						if (folderCount > 1)
							--folderCount;
						write = folders[folderCount - 1];
					}
					else if (lastChar == '.' && lastLastChar == '\\')
					{
						UBA_ASSERT(folderCount > 0);
						if (folderCount > 0)
							write = folders[folderCount - 1];
					}
					else if (lastChar == '\\')
					{
						--write;
					}
					else
					{
						if (folderCount == sizeof_array(folders))
						{
							*write = 0;
							return false;
						}
						folders[folderCount++] = write;
					}
					if (c == 0)
						break;
				}

				lastLastLastChar = lastLastChar;
				lastLastChar = lastChar;
				lastChar = c;

				*write = *read;
				read++;
				write++;
			}

			UBA_ASSERT(write);
			if (write)
				*write = 0;
			charLen = u32(write - buffer + 1);
		}
		
		if (buffer[charLen - 2] == '\\')
		{
			--charLen;
			buffer[charLen-1] = 0;
		}
		if (charLen == 3 && buffer[1] == ':') // If it is only <drive>:\ we re-add the last backslash
		{
			if (charLen == bufferCharCapacity)
				return false;
			buffer[2] = '\\';
			buffer[3] = 0;
			++charLen;
		}

		UBA_ASSERTF(charLen <= bufferCharCapacity, TC("Buffer overflow (Capacity %llu) fixing path %s"), bufferCharCapacity, fileName);

		if (outBufferCharLen)
			*outBufferCharLen = u32(charLen - 1); // Remove terminator
		return true;
#else
		if (fileName[0] == '\"')
		{
			++fileName;
			--fileNameLen;
			if (!fileNameLen)
				return false;
		}

		StringBuffer<MaxPath> tmp;
		if (fileName[0] == '~')
		{
			const char* homeDir = getenv("HOME");
			if (!homeDir || !*homeDir || TStrlen(homeDir) + fileNameLen >= tmp.capacity)
				return false;
			tmp.Append(homeDir).EnsureEndsWithSlash().Append(fileName + 1, fileNameLen - 1);
			fileName = tmp.data;
			fileNameLen = tmp.count;
		}

		u64 memPos = 0;
		if (fileName[0] != '/')
		{
			UBA_ASSERTF(workingDir && *workingDir, "Need workingDir to fix path %s", fileName);
			if (workingDirCharLen >= bufferCharCapacity)
				return false;
			if (workingDir)
			{
				memcpy(buffer, workingDir, workingDirCharLen);
				memPos = workingDirCharLen;
			}
		}
		else
		{
			while (fileNameLen > 1 && fileName[1] == '/')
			{
				++fileName;
				--fileNameLen;
			}
		}
		u64 len = fileNameLen;
		if (fileName[len - 1] == '\"')
			--len;
		if (memPos + len + 1 > bufferCharCapacity)
		{
			buffer[memPos] = 0;
			return false;
		}
		memcpy(buffer + memPos, fileName, len);
		memPos += len;
		buffer[memPos] = 0;
		//printf("PATH: %s\n", buffer);
		//fflush(stdout);

		{
			char* write = buffer;
			char* read = write;
			char* folders[128];
			u32 folderCount = 0;

			char lastLastLastChar = 0;
			char lastLastChar = 0;
			char lastChar = 0;
			while (true)
			{
				tchar c = *read;

				if (c == '/' || c == 0)
				{
					if (lastChar == '.' && lastLastChar == '.' && lastLastLastChar == '/')
					{
						if (folderCount > 1)
							--folderCount;
						write = folders[folderCount - 1];
					}
					else if (lastChar == '.' && lastLastChar == '/')
					{
						//folderCount -= 1;
						write = folders[folderCount - 1];
					}
					else if (lastChar == '/')
					{
						--write;
					}
					else
					{
						if (folderCount == sizeof_array(folders))
						{
							*write = 0;
							return false;
						}
						folders[folderCount++] = write;
					}
					if (c == 0)
						break;
				}

				lastLastLastChar = lastLastChar;
				lastLastChar = lastChar;
				lastChar = c;

				*write = *read;
				read++;
				write++;
			}

			*write = 0;
			memPos = u32(write - buffer);
		}
		
		if (memPos == 0) // If it is only drive '/' we re-add the last slash
		{
			buffer[0] = '/';
			buffer[1] = 0;
			memPos = 1;
		}
		UBA_ASSERTF(memPos + 1 <= bufferCharCapacity, TC("Buffer overflow (Capacity %llu, memPos %llu) fixing path %s"), bufferCharCapacity, memPos, fileName);
		buffer[memPos] = 0;

		if (outBufferCharLen)
			*outBufferCharLen = memPos;
		return true;
#endif
	}

	inline bool FixPath(const tchar* fileName, const tchar* workingDir, u64 workingDirCharLen, StringBufferBase& buffer)
	{
		u32 count = buffer.count;
		bool res = FixPath2(fileName, ~0u, workingDir, workingDirCharLen, buffer.data + count, buffer.capacity - count, &buffer.count);
		buffer.count += count;
		return res;
	}

	inline bool FixPath(StringBufferBase& out, StringView fileName, StringView workingDir)
	{
		u32 count = out.count;
		bool res = FixPath2(fileName.data, fileName.count, workingDir.data, workingDir.count, out.data + count, out.capacity - count, &out.count);
		out.count += count;
		return res;
	}

	inline bool IsAbsolutePath(const tchar* path)
	{
		if (!path)
			return false;
		if constexpr (IsWindows)
			return (path[0] && path[1] == ':' && (path[2] == '/' || path[2] == '\\')) || (IsUncPath(path) && path[2]);
		else
			return path[0] == '/';
	}

	inline bool IsAbsolutePath(StringView path)
	{
		if (!path.count)
			return false;
		if constexpr (IsWindows)
			return path.count >= 3 && ((path[0] && path[1] == ':' && (path[2] == '/' || path[2] == '\\')) || IsUncPath(path));
		else
			return path[0] == '/';
	}
}
