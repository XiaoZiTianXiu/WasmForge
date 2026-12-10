// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

namespace uba
{
	class Logger;
	class ProcessHandle;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class StructuredLogWriter
	{
	public:
		StructuredLogWriter(Logger& logger, const tchar* directory, u32 totalProcesses);
		~StructuredLogWriter();

		bool IsOpen() const;
		bool ProcessFinished(u32 processIndex, const ProcessHandle& process);
		bool Finish();

		StructuredLogWriter(const StructuredLogWriter&) = delete;
		StructuredLogWriter& operator=(const StructuredLogWriter&) = delete;

	private:
		struct Impl;
		Impl* m_impl;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
