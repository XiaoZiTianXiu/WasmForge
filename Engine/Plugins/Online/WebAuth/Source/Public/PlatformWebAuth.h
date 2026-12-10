// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#if  PLATFORM_IOS && !PLATFORM_TVOS
#include "IOS/IOSPlatformWebAuth.h"
#elif PLATFORM_ANDROID
#include "Android/AndroidPlatformWebAuth.h"
#else
#include "NullPlatformWebAuth.h"
#endif

