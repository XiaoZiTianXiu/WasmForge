// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WidgetConnectionConfig.h"
#include "VCamWidgetConnectionState.generated.h"

struct FVCamConnectionTargetSettings;

USTRUCT(BlueprintType)
struct VCAMCORE_API FVCamWidgetConnectionState
{
	GENERATED_BODY()

	/** A list of widgets to update */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Connection")
	TArray<FWidgetConnectionConfig> WidgetConfigs;
};