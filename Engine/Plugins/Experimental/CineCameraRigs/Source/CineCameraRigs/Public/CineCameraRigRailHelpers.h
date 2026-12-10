// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Engine/Texture2D.h"

#include "CineCameraRigRailHelpers.generated.h"

#define UE_API CINECAMERARIGS_API

UCLASS()
class UCineCameraRigRailHelpers : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/* Create a transient heatmap texture from data values*/
	UFUNCTION(BlueprintCallable, Category = "CineCameraRigRail")
	static UE_API void CreateOrUpdateSplineHeatmapTexture(UPARAM(ref) UTexture2D*& Texture, const TArray<float>& DataValues, const float LowValue, const float AverageValue, const float HighValue);
};

#undef UE_API