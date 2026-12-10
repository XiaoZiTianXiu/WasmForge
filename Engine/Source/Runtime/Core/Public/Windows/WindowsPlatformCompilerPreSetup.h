// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// HEADER_UNIT_SKIP - Cause circular dependencies for header units

#include "Microsoft/MSVCPlatformCompilerPreSetup.h"

// This is needed when compiling with header units. By default _CRT_MEMCPY_S_INLINE is "static inline"
// "static inline" means that function is private to module which causes compile errors when other windows includes uses memcpy_s and friends
#ifndef _CRT_MEMCPY_S_INLINE
	#define _CRT_MEMCPY_S_INLINE inline
#endif
