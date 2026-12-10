// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// HEADER_UNIT_SKIP - Cause circular dependencies for header units

#include "Misc/CoreMiscDefines.h"

UE_DEPRECATED_HEADER(5.7, "Use Microsoft/MSVCPlatformCompilerPreSetup.h instead.")

#if PLATFORM_MICROSOFT
#include "Microsoft/MSVCPlatformCompilerPreSetup.h"
#endif
