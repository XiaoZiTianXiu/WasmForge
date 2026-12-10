// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaRCControllerId.h"
#include "AvaDataLinkControllerMapping.generated.h"

USTRUCT(BlueprintType, DisplayName="Motion Design Data Link RC Controller Mapping")
struct FAvaDataLinkControllerMapping
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Design Data Link")
	FString OutputFieldName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Design Data Link")
	FAvaRCControllerId TargetController;
};
