// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if PLATFORM_MAC
#include <libkern/OSByteOrder.h>
#define _byteswap_ulong(x) OSSwapInt32(x)
#endif

DECLARE_LOG_CATEGORY_EXTERN(LogAppleProResMedia, Log, All);

namespace UE::AppleProResMedia
{
	/**
	 * ProResToolbox is delay loaded but needs to be manually loaded because of search path limitations.
	 * @return true if the library was loaded, false otherwise.
	 */
	bool LoadProResToolbox();
}