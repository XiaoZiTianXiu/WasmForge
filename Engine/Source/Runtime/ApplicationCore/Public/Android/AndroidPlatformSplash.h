// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================================
	AndroidSplash.h: Android platform splash screen...
==============================================================================================*/

#pragma once
#include "GenericPlatform/GenericPlatformSplash.h"

/**
 * Android splash implementation
 */
struct FAndroidSplash : public FGenericPlatformSplash
{
	// default implementation for now
};


typedef FAndroidSplash FPlatformSplash;
