// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#if __UNREAL__
#include "CoreMinimal.h"
#else
#include "windows.h"
#endif

/**
 * Default names for TextureShareCore module
 */
namespace UE::TextureShareCoreStrings
{
	static constexpr auto DefaultShareName = TEXT("DefaultShareName");

	static constexpr auto DefaultViewId = TEXT("DefaultView");

	namespace DefaultProcessName
	{
#if defined TEXTURESHARE_PROJECT_NAME
		// Use TextureShare project name as process name
		static constexpr auto SDK = TEXT(TEXTURESHARE_PROJECT_NAME);
#else
		static constexpr auto SDK = TEXT("TextureShareSDK");
#endif
		static constexpr auto UE = TEXT("UnrealEngine");
	}
};
