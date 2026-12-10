// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// HEADER_UNIT_SKIP - Not included directly

#include "HAL/Platform.h"

#if PLATFORM_WINDOWS
	#include "Windows/MinWindows.h" // HEADER_UNIT_IGNORE
#else
	#if !defined(WINDOWS_H_WRAPPER_GUARD)
	#pragma message("WARNING: do not include Microsoft/MinWindows.h directly. Use Microsoft/WindowsHWrapper.h instead")
	#endif

	#include "Microsoft/MinWindowsPrivate.h"
#endif
