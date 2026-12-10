// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/UnrealString.h"

#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#endif

THIRD_PARTY_INCLUDES_START
#include <VideoToolbox/VideoToolbox.h>
THIRD_PARTY_INCLUDES_END

class VTSessionHelpers
{
public:
    static FString CFStringToString(const CFStringRef CfString);
	static void SetVTSessionProperty(VTSessionRef Session, CFStringRef Key, int32_t Value);
	static void SetVTSessionProperty(VTSessionRef Session, CFStringRef Key, bool Value);
	static void SetVTSessionProperty(VTSessionRef Session, CFStringRef Key, CFStringRef Value);
};
