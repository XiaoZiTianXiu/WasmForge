// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API METAHUMANPLATFORM_API



class FMetaHumanMinSpec
{
public:

	static UE_API bool IsSupported();
	static UE_API FText GetMinSpec();
	static UE_API void Reset();

private:

	static UE_API bool bIsInitialized;
	static UE_API bool bIsSupported;
};

#undef UE_API
