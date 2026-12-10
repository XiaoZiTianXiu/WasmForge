// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RenderResourceViewerSettings.generated.h"

USTRUCT()
struct FRenderResourceViewerTreemapFilter
{
	GENERATED_BODY()

	UPROPERTY(config, EditAnywhere, Category = "Section")
	FString FilterString;

	UPROPERTY(config, EditAnywhere, Category = "Section")
	FString DisplayName;
};

UCLASS(MinimalAPI, config = Editor, DefaultConfig, meta = (DisplayName = "Render Resource Viewer"))
class URenderResourceViewerSettings : public UDeveloperSettings
{
	GENERATED_UCLASS_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Treemap")
	TArray<FRenderResourceViewerTreemapFilter> Filters;
};
