// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================================
	MacPlatformMiscEx.h: Mac platform additional misc functions that requires sdk depdendencies
==============================================================================================*/

#pragma once

#include "Mac/MacSystemIncludes.h"

class FMacPlatformMiscEx
{
public:
	CORE_API static NSOperatingSystemVersion GetNSOperatingSystemVersion();
	/** Width and Height are in pixels when bMatchPixelSize is true, otherwise in points. */
	CORE_API static CGDisplayModeRef GetSupportedDisplayMode(CGDirectDisplayID DisplayID, uint32 Width, uint32 Height, bool bMatchPixelSize = false);

	/**
	 * Returns if A < B returns -1, if A > B returns 1, else A == B and returns 0.
	 */
	CORE_API static int32 VersionCompare(const NSOperatingSystemVersion& VersionA, const NSOperatingSystemVersion& VersionB);

	CORE_API static id<NSObject> CommandletActivity;
};
