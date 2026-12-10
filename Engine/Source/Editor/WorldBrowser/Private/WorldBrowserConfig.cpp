// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldBrowserConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldBrowserConfig)

TObjectPtr<UWorldBrowserConfig> UWorldBrowserConfig::Instance = nullptr;

void UWorldBrowserConfig::Initialize()
{
	if(!Instance)
	{
		Instance = NewObject<UWorldBrowserConfig>(); 
		Instance->AddToRoot();
		Instance->LoadEditorConfig();
	}
}
