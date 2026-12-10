// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API METAHUMANCORE_API



class FMetaHumanSupportedRHI
{
public:

	static UE_API bool IsSupported();
	static UE_API FText GetSupportedRHINames();
	static UE_API void Reset();

private:

	static UE_API bool bIsInitialized;
	static UE_API bool bIsSupported;
};

#undef UE_API
