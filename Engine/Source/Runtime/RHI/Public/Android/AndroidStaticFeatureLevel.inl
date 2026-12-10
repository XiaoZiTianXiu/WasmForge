// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if defined(UE_ANDROID_SHADER_PLATFORM_VULKAN_SM5)
	#define UE_ANDROID_STATIC_FEATURE_LEVEL ERHIFeatureLevel::SM5
#else
	#define UE_ANDROID_STATIC_FEATURE_LEVEL ERHIFeatureLevel::ES3_1
#endif

struct FStaticFeatureLevel
{
	inline FStaticFeatureLevel(const ERHIFeatureLevel::Type InFeatureLevel)
	{
		checkSlow(InFeatureLevel == UE_ANDROID_STATIC_FEATURE_LEVEL);
	}

	inline FStaticFeatureLevel(const TEnumAsByte<ERHIFeatureLevel::Type> InFeatureLevel)
	{
		checkSlow(InFeatureLevel.GetValue() == UE_ANDROID_STATIC_FEATURE_LEVEL);
	}

	inline operator ERHIFeatureLevel::Type() const
	{
		return UE_ANDROID_STATIC_FEATURE_LEVEL;
	}

	inline bool operator == (const ERHIFeatureLevel::Type Other) const
	{
		return Other == UE_ANDROID_STATIC_FEATURE_LEVEL;
	}

	inline bool operator != (const ERHIFeatureLevel::Type Other) const
	{
		return Other != UE_ANDROID_STATIC_FEATURE_LEVEL;
	}

	inline bool operator <= (const ERHIFeatureLevel::Type Other) const
	{
		return UE_ANDROID_STATIC_FEATURE_LEVEL <= Other;
	}

	inline bool operator < (const ERHIFeatureLevel::Type Other) const
	{
		return UE_ANDROID_STATIC_FEATURE_LEVEL < Other;
	}

	inline bool operator >= (const ERHIFeatureLevel::Type Other) const
	{
		return UE_ANDROID_STATIC_FEATURE_LEVEL >= Other;
	}

	inline bool operator > (const ERHIFeatureLevel::Type Other) const
	{
		return UE_ANDROID_STATIC_FEATURE_LEVEL > Other;
	}
};
