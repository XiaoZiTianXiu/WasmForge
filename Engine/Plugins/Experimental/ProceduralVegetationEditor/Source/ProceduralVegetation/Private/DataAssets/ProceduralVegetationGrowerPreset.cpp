// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataAssets/ProceduralVegetationGrowerPreset.h"

void UProceduralVegetationGrowerPreset::PostLoad()
{
	Super::PostLoad();

	if (GrowthParams.Auxin.MinGravitationalDot != 0.0f)
	{
		GrowthParams.GravityParams.MinGravitationalDot = GrowthParams.Auxin.MinGravitationalDot;
		GrowthParams.Auxin.MinGravitationalDot = 0.0f;
	}
}
