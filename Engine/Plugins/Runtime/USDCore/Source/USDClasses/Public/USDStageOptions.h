// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "USDStageOptions.generated.h"

struct FAnalyticsEventAttribute;

UENUM(BlueprintType)
enum class EUsdUpAxis : uint8
{
	YAxis,
	ZAxis,
};

USTRUCT(BlueprintType)
struct FUsdStageOptions
{
	GENERATED_BODY()

	/** MetersPerUnit to use for the stage. Defaults to 0.01 (i.e. 1cm per unit, which equals UE units) */
	UPROPERTY(EditAnywhere, config, BlueprintReadWrite, Category = "Stage options")
	double MetersPerUnit = 0.01;

	/** UpAxis to use for the stage. Defaults to ZAxis, which equals the UE convention */
	UPROPERTY(EditAnywhere, config, BlueprintReadWrite, Category = "Stage options")
	EUsdUpAxis UpAxis = EUsdUpAxis::ZAxis;
};

namespace UsdUtils
{
	USDCLASSES_API void AddAnalyticsAttributes(const FUsdStageOptions& Options, TArray<FAnalyticsEventAttribute>& InOutAttributes);

	USDCLASSES_API void HashForExport(const FUsdStageOptions& Options, FSHA1& HashToUpdate);
}
