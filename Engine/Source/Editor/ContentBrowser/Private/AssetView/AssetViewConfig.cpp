// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetView/AssetViewConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetViewConfig)

TObjectPtr<UAssetViewConfig> UAssetViewConfig::Instance = nullptr;

void UAssetViewConfig::Initialize()
{
	if (!Instance)
	{
		Instance = NewObject<UAssetViewConfig>();
		Instance->AddToRoot();
	}
}

FAssetViewInstanceConfig& UAssetViewConfig::GetInstanceConfig(FName ViewName)
{
	return Instance->Instances.FindOrAdd(ViewName);
}
