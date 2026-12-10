// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	HANDLE g_hostProcess;
	WineFdMappingFunctions g_wineFdMapping;
	#include "UbaFileMapping.inl"

	////////////////////////////////////////////////////////////////////////////////////////////////////

	bool FileMapping_GetWineBackend(FileMappingBackend& out, Logger& logger, HMODULE wineDll)
	{
		#define UBA_FM_FUNC(func) \
			auto func##Func = (decltype(FileMapping_##func)*)(void*)GetProcAddress(wineDll, "FileMapping_" #func); \
			if (!func##Func) return logger.Warning(TC("FileMapping_" #func " is not exported from wine dll"));
		UBA_FM_FUNCTIONS
		#undef UBA_FM_FUNC

		#define UBA_FM_FUNC(func) out.func = func##Func;
		UBA_FM_FUNCTIONS
		#undef UBA_FM_FUNC
		out.linuxBackend = true;
		return true;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
