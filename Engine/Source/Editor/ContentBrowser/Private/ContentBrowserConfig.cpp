// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowserConfig.h"

#include "ContentBrowserLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ContentBrowserConfig)

TObjectPtr<UContentBrowserConfig> UContentBrowserConfig::Instance = nullptr;

UContentBrowserFavoriteProjectSettings* UContentBrowserFavoriteProjectSettings::Get()
{
	return GetMutableDefault<UContentBrowserFavoriteProjectSettings>();
}

void UContentBrowserConfig::Initialize()
{
	if (!Instance)
	{
		Instance = NewObject<UContentBrowserConfig>(); 
		Instance->AddToRoot();
	}
}
