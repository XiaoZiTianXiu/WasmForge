// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"
#include "ProceduralVegetation.h"
#include "ProceduralVegetationLink.generated.h"

UCLASS(MinimalAPI)
class UProceduralVegetationLink : public UAssetUserData
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = Settings)
	TObjectPtr<UProceduralVegetation> Source;
};
