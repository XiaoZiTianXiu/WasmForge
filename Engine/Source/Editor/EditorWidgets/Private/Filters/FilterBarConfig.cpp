// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/FilterBarConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FilterBarConfig)

TObjectPtr<UFilterBarConfig> UFilterBarConfig::Instance = nullptr;

void UFilterBarConfig::Initialize()
{
	if(!Instance)
	{
		Instance = NewObject<UFilterBarConfig>(); 
		Instance->AddToRoot();
	}
}
