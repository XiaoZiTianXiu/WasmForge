// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#define PLATFORM_WINDOWS 1
#define PLATFORM_MAC 0
#define PLATFORM_LINUX 0

#include <winsock2.h>
#include <stdint.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdio.h>
#include "../Core/Public/UbaBase.h"
#include "../Common/Public/UbaSocket.h"
#include "../Core/Public/UbaFileMapping.h"
#include "../Common/Public/UbaWineFileSystemAbi.h"
#include "UbaWineWin32Defs.h"

// The linux side can't include windows.h, so its copies of the values are checked here
static_assert(uba::win32::FileAttributeReadOnly == FILE_ATTRIBUTE_READONLY);
static_assert(uba::win32::FileAttributeHidden == FILE_ATTRIBUTE_HIDDEN);
static_assert(uba::win32::FileAttributeSystem == FILE_ATTRIBUTE_SYSTEM);
static_assert(uba::win32::FileAttributeDirectory == FILE_ATTRIBUTE_DIRECTORY);
static_assert(uba::win32::FileAttributeArchive == FILE_ATTRIBUTE_ARCHIVE);
static_assert(uba::win32::FileAttributeReparsePoint == FILE_ATTRIBUTE_REPARSE_POINT);
static_assert(uba::win32::GenericRead == GENERIC_READ);
static_assert(uba::win32::GenericWrite == GENERIC_WRITE);
static_assert(uba::win32::AccessDelete == DELETE);
static_assert(uba::win32::AccessSynchronize == SYNCHRONIZE);
static_assert(uba::win32::FileReadAttributes == FILE_READ_ATTRIBUTES);
static_assert(uba::win32::FileWriteAttributes == FILE_WRITE_ATTRIBUTES);
static_assert(uba::win32::FileShareRead == FILE_SHARE_READ);
static_assert(uba::win32::CreateNew == CREATE_NEW);
static_assert(uba::win32::CreateAlways == CREATE_ALWAYS);
static_assert(uba::win32::OpenExisting == OPEN_EXISTING);
static_assert(uba::win32::FileFlagBackupSemantics == FILE_FLAG_BACKUP_SEMANTICS);
static_assert(uba::win32::FileFlagSequentialScan == FILE_FLAG_SEQUENTIAL_SCAN);
static_assert(uba::win32::FileFlagRandomAccess == FILE_FLAG_RANDOM_ACCESS);
static_assert(uba::win32::FileFlagNoBuffering == FILE_FLAG_NO_BUFFERING);
static_assert(uba::win32::ErrorSuccess == ERROR_SUCCESS);
static_assert(uba::win32::ErrorFileNotFound == ERROR_FILE_NOT_FOUND);
static_assert(uba::win32::ErrorPathNotFound == ERROR_PATH_NOT_FOUND);
static_assert(uba::win32::ErrorTooManyOpenFiles == ERROR_TOO_MANY_OPEN_FILES);
static_assert(uba::win32::ErrorAccessDenied == ERROR_ACCESS_DENIED);
static_assert(uba::win32::ErrorInvalidHandle == ERROR_INVALID_HANDLE);
static_assert(uba::win32::ErrorGenFailure == ERROR_GEN_FAILURE);
static_assert(uba::win32::ErrorFileExists == ERROR_FILE_EXISTS);
static_assert(uba::win32::ErrorInvalidParameter == ERROR_INVALID_PARAMETER);
static_assert(uba::win32::ErrorDiskFull == ERROR_DISK_FULL);
static_assert(uba::win32::ErrorFileTooLarge == ERROR_FILE_TOO_LARGE);
static_assert(uba::win32::ErrorIoDevice == ERROR_IO_DEVICE);

// NOTE, README
// Must use "WINAPI" on function and add Windows.def


extern "C" NTSYSAPI NTSTATUS CDECL wine_server_handle_to_fd( HANDLE handle, unsigned int access, int *unix_fd, unsigned int *options );

extern int UnixGetsockopt(int fd, int level, int optname, char* optval, int* optlen);
extern int UnixSetsockopt(int fd, int level, int optname, char* optval, int optlen);
extern int UnixGetTcpInfo(int fd, void* buf, int* len);
//extern bool UnixGetTcpAutoTuning(int* outReadMin, int* outReadDefault, int* outReadMax, int* outWriteMin, int* outWriteDefault, int* outWriteMax);
extern int UnixKillTcpHogs(unsigned short port);
extern int UnixErrnoToWSA(int e);

extern "C" INT WINAPI GetLinuxTcpInfo(SOCKET s, void* buf, INT* len)
{
	int fd = -1;
	if (wine_server_handle_to_fd((HANDLE)s, 0, &fd, NULL) != 0)
		return -1;
	int res = UnixGetTcpInfo(fd, buf, len);
	close(fd);
	return res;
}

int UNIX_IPPROTO_TCP = 6;
int TCP_CONGESTION = 13;

extern "C" bool WINAPI GetCongestionAlgorithm(SOCKET s, char* out, int outCapacity)
{
	int fd = -1;
	if (wine_server_handle_to_fd((HANDLE)s, 0, &fd, NULL) != 0)
		return -1;
	int res = UnixGetsockopt(fd, UNIX_IPPROTO_TCP, TCP_CONGESTION, out, &outCapacity);
	close(fd);
	return res == 0;
}

extern "C" bool WINAPI SetCongestionAlgorithm(SOCKET s, char* value, int valuelen)
{
	int fd = -1;
	if (wine_server_handle_to_fd((HANDLE)s, 0, &fd, NULL) != 0)
		return -1;
	int res = UnixSetsockopt(fd, UNIX_IPPROTO_TCP, TCP_CONGESTION, value, valuelen);
	close(fd);
	return res == 0;
}


extern "C" bool WINAPI GetTcpAutoTuning(int* outReadMin, int* outReadDefault, int* outReadMax, int* outWriteMin, int* outWriteDefault, int* outWriteMax)
{
	return false;//UnixGetTcpAutoTuning(outReadMin, outReadDefault, outReadMax, outWriteMin, outWriteDefault, outWriteMax);
}

extern "C" bool WINAPI KillTcpHogs(unsigned short port)
{
	return UnixKillTcpHogs(port) == 0;
}

extern "C" uba::Socket WINAPI SocketCreate(int family, int type, int protocol)
{
	return uba::SocketCreate(family, type, protocol);
}
extern "C" int WINAPI SocketConnect(uba::Socket s, const sockaddr* addr, unsigned int addrSize, bool isBlocking)
{
	return uba::SocketConnect(s, addr, addrSize, isBlocking);
}
extern "C" int WINAPI SocketClose(uba::Socket s)
{
	return uba::SocketClose(s);
}
extern "C" int WINAPI SocketSetBlocking(uba::Socket s, bool blocking)
{
	return uba::SocketSetBlocking(s, blocking);
}
extern "C" int WINAPI SocketReuseAddr(uba::Socket s)
{
	return uba::SocketReuseAddr(s);
}
extern "C" int WINAPI SocketBind(uba::Socket s, const sockaddr* addr, unsigned int addrSize)
{
	return uba::SocketBind(s, addr, addrSize);
}
extern "C" int WINAPI SocketListen(uba::Socket s)
{
	return uba::SocketListen(s);
}
extern "C" int WINAPI SocketSetKeepAlive(uba::Socket s, int keepAliveTime, int keepAliveTimeInterval)
{
	return uba::SocketSetKeepAlive(s, keepAliveTime, keepAliveTimeInterval);
}
extern "C" int WINAPI SocketSetUserTimeout(uba::Socket s, int timeoutMs)
{
	return uba::SocketSetUserTimeout(s, timeoutMs);
}
extern "C" int WINAPI SocketGetLastError()
{
	return UnixErrnoToWSA(uba::SocketGetLastError());
}
extern "C" int WINAPI SocketSetNoDelay(uba::Socket s)
{
	return uba::SocketSetNoDelay(s);
}
extern "C" int WINAPI SocketSetLinger(uba::Socket s, int lingerSeconds)
{
	return uba::SocketSetLinger(s, lingerSeconds);
}
extern "C" int WINAPI SocketSetTimeout(uba::Socket s, int timeoutMs)
{
	return uba::SocketSetTimeout(s, timeoutMs);
}
extern "C" int WINAPI SocketSetRecvBuf(uba::Socket s, int size)
{
	return uba::SocketSetRecvBuf(s, size);
}
extern "C" int WINAPI SocketSetSendBuf(uba::Socket s, int size)
{
	return uba::SocketSetSendBuf(s, size);
}
extern "C" int WINAPI SocketSetPriority(uba::Socket s)
{
	return uba::SocketSetPriority(s);
}
extern "C" int WINAPI SocketPoll(uba::Socket s, int events, int timeoutMs, int* outRevents)
{
	return uba::SocketPoll(s, events, timeoutMs, outRevents);
}
extern "C" uba::Socket WINAPI SocketAccept(uba::Socket s, sockaddr* outAddr, int addrLen)
{
	return uba::SocketAccept(s, outAddr, addrLen);
}
extern "C" int WINAPI SocketRecv(uba::Socket s, void* data, int len)
{
	return uba::SocketRecv(s, data, len);
}
extern "C" int WINAPI SocketRecv2(uba::Socket s, uba::RecvBuf* bufs, int bufCount)
{
	return uba::SocketRecv2(s, bufs, bufCount);
}
extern "C" int WINAPI SocketSend(uba::Socket s, uba::SendBuf* bufs, int bufCount)
{
	return uba::SocketSend(s, bufs, bufCount);
}
extern "C" bool WINAPI SocketShouldPoll(bool* outRetry)
{
	return uba::SocketShouldPoll(outRetry);
}
extern "C" int WINAPI SocketCheckConnect(uba::Socket s, bool* outTimedOut)
{
	return uba::SocketCheckConnect(s, outTimedOut);
}
extern "C" int WINAPI SocketShutdown(uba::Socket s)
{
	return uba::SocketShutdown(s);
}
extern "C" int WINAPI SocketGetCongestionAlgorithm(uba::Socket s, char* out, int outCapacity)
{
	return uba::SocketGetCongestionAlgorithm(s, out, outCapacity);
}
extern "C" int WINAPI SocketGetRecvBuf(uba::Socket s, int& outSize)
{
	return uba::SocketGetRecvBuf(s, outSize);
}
extern "C" int WINAPI SocketGetSendBuf(uba::Socket s, int& outSize)
{
	return uba::SocketGetSendBuf(s, outSize);
}
extern "C" int WINAPI SocketPoll2(uba::Socket s, int events, int timeoutMs, uba::Socket wakeupSocket, int* outRevents)
{
	return uba::SocketPoll2(s, events, timeoutMs, wakeupSocket, outRevents);
}
extern "C" uba::Socket WINAPI SocketCreateWakeupSocket()
{
	return uba::SocketCreateWakeupSocket();
}
extern "C" int WINAPI SocketWakeup(uba::Socket wakeupSocket)
{
	return uba::SocketWakeup(wakeupSocket);
}

extern "C" int WINAPI SocketGetTcpInfo(uba::Socket s, uba::TcpSocketInfo& out)
{
	return uba::SocketGetTcpInfo(s, out);
}

extern "C" char* CDECL wine_get_unix_file_name(const wchar_t* dosW); // wine kernelbase

namespace uba // Linux side, UbaWineLinux.cpp and UbaWineFileSystemLinux.cpp
{
	bool FileMapping_ResolveBackingUnix(Logger&, const char* preferredDirUnix, u64 shmFloorBytes, char* outEnv, int outEnvCap);
	u32 UnixFs_LastErrorToWin32();
	void UnixFs_Init(char* const* drivePrefixes);
	u32 UnixFs_Stat(const u16* path, u32 pathLen, u32 flags, WineFsStat& out);
	u32 UnixFs_OpenDir(const u16* path, u32 pathLen, u64& outDir, WineFsStat& outDirStat);
	u32 UnixFs_ReadDir(u64 dir, u8* buffer, u32 capacity, u32& outUsed);
	void UnixFs_CloseDir(u64 dir);
	u32 UnixFs_CreateFile(const u16* path, u32 pathLen, u32 desiredAccess, u32 shareMode, u32 createDisposition, u32 flagsAndAttributes, u32 createFlags, int& outFd);
	u32 UnixFs_Read(int fd, void* buffer, u32 size, u32& outRead);
	u32 UnixFs_Write(int fd, const void* buffer, u32 size, u32& outWritten);
	u32 UnixFs_Seek(int fd, u64 position);
	u32 UnixFs_SetEndOfFile(int fd, u64 size);
	u32 UnixFs_FStat(int fd, WineFsStat& out);
	u32 UnixFs_SetLastWriteTime(int fd, u64 fileTime);
	u32 UnixFs_Close(int fd);
	u32 UnixFs_MoveFile(const u16* from, u32 fromLen, const u16* to, u32 toLen);
	u32 UnixFs_DeleteFile(const u16* path, u32 pathLen);
	u32 UnixFs_LinkUnnamed(int fd, const u16* path, u32 pathLen);
	u32 UnixFs_GetFallbackReason();
}

using FileMappingHandle = uba::FileMappingHandle;
using tchar = uba::tchar;
using u8 = uba::u8;
using MemoryMapType = uba::MemoryMapType;
using u32 = uba::u32;
using u64 = uba::u64;
using FileHandle = uba::FileHandle;

extern "C" FileMappingHandle WINAPI FileMapping_Create(uba::Logger& logger, u32 flProtect, u64 maxSize, const tchar* name, const tchar* hint)
{
	return uba::FileMapping_Create(logger, flProtect, maxSize, name, hint);
}

// The linux side reports errno through a thread local shim, forward it so the windows caller's GetLastError sees it
extern "C" FileMappingHandle WINAPI FileMapping_CreateFromFile(uba::Logger& logger, FileHandle file, u32 flProtect, u64 maxSize, const tchar* hint)
{
	FileMappingHandle res = uba::FileMapping_CreateFromFile(logger, file, flProtect, maxSize, hint);
	if (!res.IsValid())
		::SetLastError(uba::UnixFs_LastErrorToWin32());
	return res;
}
extern "C" u8* WINAPI FileMapping_Map(uba::Logger& logger, FileMappingHandle fileMappingObject, u32 dwDesiredAccess, u64 offset, u64 dwNumberOfBytesToMap, bool allowDiscard)
{
	u8* res = uba::FileMapping_Map(logger, fileMappingObject, dwDesiredAccess, offset, dwNumberOfBytesToMap, allowDiscard);
	if (!res)
		::SetLastError(uba::UnixFs_LastErrorToWin32());
	return res;
}
extern "C" bool WINAPI FileMapping_Commit(uba::Logger& logger, void* address, u64 size, bool allowDiscard)
{
	return uba::FileMapping_Commit(logger, address, size, allowDiscard);
}
extern "C" bool WINAPI FileMapping_Commit2(uba::Logger& logger, FileMappingHandle fileMappingObject, u64 offset, void* address, u64 size, bool allowDiscard)
{
	return uba::FileMapping_Commit2(logger, fileMappingObject, offset, address, size, allowDiscard);
}
extern "C" bool WINAPI FileMapping_Unmap(uba::Logger& logger, const void* lpBaseAddress, u64 bytesToUnmap, const tchar* hint, bool allowDiscard)
{
	return uba::FileMapping_Unmap(logger, lpBaseAddress, bytesToUnmap, hint, allowDiscard);
}
extern "C" bool WINAPI FileMapping_Close(uba::Logger& logger, FileMappingHandle h, const tchar* hint)
{
	return uba::FileMapping_Close(logger, h, hint);
}
extern "C" void* WINAPI FileMapping_ReservePlaceholder(void* baseAddress, u64 capacity)
{
	return uba::FileMapping_ReservePlaceholder(baseAddress, capacity);
}
extern "C" void* WINAPI FileMapping_MapPlaceholder(FileMappingHandle handle, MemoryMapType mapType, void* targetAddress, u64 targetOffset, u64 targetCapacity, u64 handleOffset, u64 size)
{
	return uba::FileMapping_MapPlaceholder(handle, mapType, targetAddress, targetOffset, targetCapacity, handleOffset, size);
}
extern "C" bool WINAPI FileMapping_UnmapPlaceholder(void* memory, u64 capacity, u64 mappedSize, u64* subMappings, u64 subMappingsCount)
{
	return uba::FileMapping_UnmapPlaceholder(memory, capacity, mappedSize, subMappings, subMappingsCount);
}
extern "C" FileMappingHandle WINAPI FileMapping_DuplicateFromHost(FileMappingHandle handle, const char* hint)
{
	return uba::FileMapping_DuplicateFromHost(handle, hint);
}
extern "C" u8* WINAPI FileMapping_MapFromHost(FileMappingHandle handle, u64 size, u64 offset, bool writable, const char* hint)
{
	return uba::FileMapping_MapFromHost(handle, size, offset, writable, hint);
}
extern "C" u8* WINAPI FileMapping_MapFromHost2(FileMappingHandle handle, u64 size, u64 offset, MemoryMapType mapType, void* targetAddress, const char* hint)
{
	return uba::FileMapping_MapFromHost2(handle, size, offset, mapType, targetAddress, hint);
}

extern "C" bool WINAPI FileMapping_ResolveBacking(uba::Logger& logger, const tchar* preferredDir, u64 shmFloorBytes, char* outEnv, int outEnvCap)
{
	char* unixDir = preferredDir ? wine_get_unix_file_name(preferredDir) : nullptr; // HeapAlloc'd, leaked once per session
	return uba::FileMapping_ResolveBackingUnix(logger, unixDir, shmFloorBytes, outEnv, outEnvCap);
}

extern "C" u32 WINAPI FileSystem_Init()
{
	static char* drivePrefixes[26]; // HeapAlloc'd by wine, kept for the lifetime of the process
	for (u32 i = 0; i != 26; ++i)
	{
		if (drivePrefixes[i])
			continue;
		wchar_t root[] = { wchar_t(L'a' + i), L':', L'\\', 0 };
		drivePrefixes[i] = wine_get_unix_file_name(root);
	}
	uba::UnixFs_Init(drivePrefixes);
	return uba::WineFsVersion;
}
extern "C" u32 WINAPI FileSystem_Stat(const wchar_t* path, u32 pathLen, u32 flags, uba::WineFsStat* out)
{
	return uba::UnixFs_Stat((const uba::u16*)path, pathLen, flags, *out);
}
extern "C" u32 WINAPI FileSystem_OpenDir(const wchar_t* path, u32 pathLen, u64* outDir, uba::WineFsStat* outDirStat)
{
	return uba::UnixFs_OpenDir((const uba::u16*)path, pathLen, *outDir, *outDirStat);
}
extern "C" u32 WINAPI FileSystem_ReadDir(u64 dir, u8* buffer, u32 capacity, u32* outUsed)
{
	return uba::UnixFs_ReadDir(dir, buffer, capacity, *outUsed);
}
extern "C" void WINAPI FileSystem_CloseDir(u64 dir)
{
	uba::UnixFs_CloseDir(dir);
}

extern "C" u32 WINAPI FileSystem_CreateFile(const wchar_t* path, u32 pathLen, u32 desiredAccess, u32 shareMode, u32 createDisposition, u32 flagsAndAttributes, u32 createFlags, int* outFd)
{
	return uba::UnixFs_CreateFile((const uba::u16*)path, pathLen, desiredAccess, shareMode, createDisposition, flagsAndAttributes, createFlags, *outFd);
}
extern "C" u32 WINAPI FileSystem_Read(int fd, void* buffer, u32 size, u32* outRead)
{
	return uba::UnixFs_Read(fd, buffer, size, *outRead);
}
extern "C" u32 WINAPI FileSystem_Write(int fd, const void* buffer, u32 size, u32* outWritten)
{
	return uba::UnixFs_Write(fd, buffer, size, *outWritten);
}
extern "C" u32 WINAPI FileSystem_Seek(int fd, u64 position)
{
	return uba::UnixFs_Seek(fd, position);
}
extern "C" u32 WINAPI FileSystem_SetEndOfFile(int fd, u64 size)
{
	return uba::UnixFs_SetEndOfFile(fd, size);
}
extern "C" u32 WINAPI FileSystem_FStat(int fd, uba::WineFsStat* out)
{
	return uba::UnixFs_FStat(fd, *out);
}
extern "C" u32 WINAPI FileSystem_SetLastWriteTime(int fd, u64 fileTime)
{
	return uba::UnixFs_SetLastWriteTime(fd, fileTime);
}
extern "C" u32 WINAPI FileSystem_Close(int fd)
{
	return uba::UnixFs_Close(fd);
}
extern "C" u32 WINAPI FileSystem_MoveFile(const wchar_t* from, u32 fromLen, const wchar_t* to, u32 toLen)
{
	return uba::UnixFs_MoveFile((const uba::u16*)from, fromLen, (const uba::u16*)to, toLen);
}
extern "C" u32 WINAPI FileSystem_DeleteFile(const wchar_t* path, u32 pathLen)
{
	return uba::UnixFs_DeleteFile((const uba::u16*)path, pathLen);
}
extern "C" u32 WINAPI FileSystem_LinkUnnamed(int fd, const wchar_t* path, u32 pathLen)
{
	return uba::UnixFs_LinkUnnamed(fd, (const uba::u16*)path, pathLen);
}
extern "C" u32 WINAPI FileSystem_GetFallbackReason()
{
	return uba::UnixFs_GetFallbackReason();
}
