// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// HEADER_UNIT_SKIP - Not included directly

#if PLATFORM_WINDOWS
	#include "Windows/HideWindowsPlatformAtomics.h"
#else
	#include "Microsoft/HideMicrosoftPlatformAtomicsPrivate.h"
#endif
