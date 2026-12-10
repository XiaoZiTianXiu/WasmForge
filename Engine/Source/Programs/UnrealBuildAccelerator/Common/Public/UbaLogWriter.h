// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

namespace uba
{
	enum LogEntryType : u8
	{
		LogEntryType_Error = 0,
		LogEntryType_Warning = 1,
		LogEntryType_Info = 2,
		LogEntryType_Detail = 3,
		LogEntryType_Debug = 4,
	};

	class LogWriter
	{
	public:
		virtual ~LogWriter() = default;
		virtual void BeginScope() = 0;
		virtual void EndScope() = 0;
		virtual void Log(LogEntryType type, const tchar* str, u32 strLen, const tchar* prefix = nullptr, u32 prefixLen = 0) = 0;
	};

	UBA_API extern LogWriter& g_consoleLogWriter;
	UBA_API extern LogWriter& g_nullLogWriter;
}
