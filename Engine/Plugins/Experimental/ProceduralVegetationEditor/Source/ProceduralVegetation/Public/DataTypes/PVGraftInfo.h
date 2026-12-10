// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PVFoliageInfo.h"

#include "PVGraftInfo.generated.h"

USTRUCT()
struct PROCEDURALVEGETATION_API FPVGraftInfo
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Info", meta=(Tooltip="When enabled, this entry acts as a placement mask only — no graft is spawned and its input pin is hidden. Use to block attachment points matching these conditions without spawning a graft"))
	bool bUseAsMask = false;

	UPROPERTY(EditAnywhere, Category="Info", meta=(ShowInnerProperties, FullyExpand="true", Tooltip="Target values (0–1) used by the Graft Distributor to pick this entry: the distributor selects the entry whose Attributes are closest to each attachment point's sampled values."))
	FPVDistributionConditions Attributes;
};
