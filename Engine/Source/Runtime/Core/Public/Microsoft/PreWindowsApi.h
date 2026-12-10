// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// HEADER_UNIT_SKIP - Not included directly

#include "HAL/Platform.h"

#if PLATFORM_WINDOWS
	#include "Windows/PreWindowsApi.h" // HEADER_UNIT_IGNORE
#else
	// this file should only be included from WindowsHWrapper.h
	#if !defined(WINDOWS_H_WRAPPER_GUARD) 
	#pragma message("WARNING: do not include Microsoft/PreWindowsApi.h directly. Use Microsoft/WindowsHWrapper.h or Microsoft/AllowMicrosoftPlatformTypes.h instead") 
	#endif

	#include "Microsoft/PreWindowsApiPrivate.h"
#endif
