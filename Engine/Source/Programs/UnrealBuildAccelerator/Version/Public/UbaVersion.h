// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace uba
{
	#if PLATFORM_WINDOWS
	using tchar = wchar_t;
	#else
	using tchar = char;
	#endif

	const tchar* GetVersionString();
}