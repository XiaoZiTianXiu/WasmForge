// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "CoreTypes.h"

#if USE_ANDROID_JNI

namespace AndroidVKQuality
{
	bool LoadVkQuality(const char* GLESVersionString, void* VulkanPhysicalDeviceProperties);
	void UnloadVkQuality();
	FString GetVKQualityRecommendation();
} // namespace

#endif