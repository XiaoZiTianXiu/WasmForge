// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// HEADER_UNIT_SKIP - Not included directly

#if PLATFORM_WINDOWS
	#include "Windows/PostWindowsApi.h"
#else
	// this file should only be included from WindowsHWrapper.h
	#if !defined(WINDOWS_H_WRAPPER_GUARD) 
	#pragma message("WARNING: do not include Microsoft/PostWindowsApi.h directly. Use Microsoft/WindowsHWrapper.h or Microsoft/HideMicrosoftPlatformTypes.h instead") 
	#endif

	#include "Microsoft/PostWindowsApiPrivate.h"
#endif
