// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"
#include "BodyUserData.generated.h"

/**
 * Asset user data attached to the merged body and face skeletal mesh.
 */
UCLASS(MinimalAPI)
class UChaosOutfitAssetBodyUserData : public UAssetUserData
{
	GENERATED_BODY()

public:
	static inline constexpr float InvalidMeasurement = 0.f;

	UPROPERTY(VisibleAnywhere, Category = "Measurements")
	TMap<FString, float> Measurements;
};
