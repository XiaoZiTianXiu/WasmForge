// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "HAL/Platform.h"

#if PLATFORM_WINDOWS
	#include "Windows/WindowsHWrapper.h" // HEADER_UNIT_IGNORE
#else
	#include "CoreTypes.h"
	#include "HAL/PlatformMemory.h"

	#if defined(WINDOWS_H_WRAPPER_GUARD)
	#error WINDOWS_H_WRAPPER_GUARD already defined
	#endif
	#define WINDOWS_H_WRAPPER_GUARD
	
	#include "Microsoft/PreWindowsApiPrivate.h"
	#ifndef STRICT
	#define STRICT
	#endif
	#include "Microsoft/MinWindowsPrivate.h"
	#include "Microsoft/PostWindowsApiPrivate.h"
	
	#undef WINDOWS_H_WRAPPER_GUARD
#endif
