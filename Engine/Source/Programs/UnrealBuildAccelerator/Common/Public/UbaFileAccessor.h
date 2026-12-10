// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaFile.h"
#include "UbaFileMapping.h"

namespace uba
{
	class FileAccessor
	{
	public:
		FileAccessor(Logger& logger, const tchar* fileName);
		~FileAccessor();

		// tempPath is only used by posix (and windows under wine with direct linux file access) and will create a temp file and then move it to place when done. (Since DeleteOnClose does not exist)
		bool CreateWrite(bool allowRead = false, u32 flagsAndAttributes = DefaultAttributes(), u64 size = 0, const tchar* tempPath = nullptr, bool enableCompression = false);
		bool CreateMemoryWrite(bool allowRead = false, u32 flagsAndAttributes = DefaultAttributes(), u64 size = 0, const tchar* tempPath = nullptr, bool enableCompression = false);
		bool Close(u64* lastWriteTime = nullptr);

		bool Write(const void* data, u64 dataLen, u64 offset = 0, bool lastWrite = false);

		bool OpenRead();
		bool OpenMemoryRead(u64 offset = 0, bool errorOnFail = true);


		const tchar* GetFileName() { return m_fileName; }
		inline FileHandle GetHandle() { return m_fileHandle; }
		inline u8* GetData() { return m_data; }
		inline u64 GetSize() { return m_size; }

		// Can be called if file is opened
		bool GetFileBasicInformationByHandle(FileBasicInformation& out);

	private:
		bool InternalCreateWrite(bool allowRead, u32 flagsAndAttributes, u64 size, const tchar* tempPath, bool isMemoryMap, bool enableCompression);
		#if PLATFORM_WINDOWS
		bool InternalCreateWriteWine(u32 flagsAndAttributes, u64 size, const tchar* tempPath);
		bool InternalCloseWine(bool success, u64* lastWriteTime);
		bool LinkUnnamedWine();
		#endif
		bool InternalWrite(const void* data, u64 dataLen, u64 offset, bool lastWrite);
		bool InternalClose(bool success, u64* lastWriteTime);
		Logger& m_logger;
		const tchar* m_fileName;
		FileHandle m_fileHandle = InvalidFileHandle;
		FileMappingHandle m_mappingHandle;
		u64 m_size = 0;
		u8* m_data = nullptr;
		u32 m_flagsAndAttributes = 0;
		bool m_isWrite = false;

		const tchar* m_tempPath = nullptr; // Only used on posix and under wine with direct linux file access
		u32 m_tempFileIndex = 0;
		#if PLATFORM_WINDOWS
		bool m_wineDirect = false;
		bool m_wineUnnamed = false;
		#endif

		u32 m_writeThroughBufferSize = 0;
		u8* m_writeThroughBuffer = nullptr;
		u64 m_writeThroughBufferPos = 0;
	};
}