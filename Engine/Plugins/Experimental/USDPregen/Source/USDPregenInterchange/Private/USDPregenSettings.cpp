// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "USDPregenSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(USDPregenSettings)

UUSDPregenSettings::UUSDPregenSettings()
{
	ImportContentPath.Path = TEXT("/Game");

	Pipelines.Add(FSoftObjectPath(TEXT("/USDPregen/Pipelines/USDPregenAssetsPipeline.USDPregenAssetsPipeline")));
	Pipelines.Add(FSoftObjectPath(TEXT("/USDPregen/Pipelines/USDPregenLevelPipeline.USDPregenLevelPipeline")));
	Pipelines.Add(FSoftObjectPath(TEXT("/USDPregen/Pipelines/USDPregenUSDPipeline.USDPregenUSDPipeline")));
	Pipelines.Add(FSoftObjectPath(TEXT("/Interchange/Pipelines/DefaultMaterialXPipeline.DefaultMaterialXPipeline")));
	Pipelines.Add(FSoftObjectPath(TEXT("/USDPregen/Pipelines/USDPregenPipeline.USDPregenPipeline")));
}

#if WITH_EDITOR
void UUSDPregenSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	UDeveloperSettings::PostEditChangeProperty(PropertyChangedEvent);

	SaveConfig();
}
#endif	// WITH_EDITOR
