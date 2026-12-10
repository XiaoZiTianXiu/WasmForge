// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"
#include "MLDeformerMorphModelQualityLevel.generated.h"

/** 
 * A quality level for the Morph Model.
 * Each quality level contains the maximum number of active morph targets.
 */
USTRUCT()
struct FMLDeformerMorphModelQualityLevel
{
	GENERATED_USTRUCT_BODY()

public:
	int32 GetMaxActiveMorphs() const						{ return MaxActiveMorphs; }
	void SetMaxActiveMorphs(int32 NumMorphs)				{ MaxActiveMorphs = NumMorphs; }

public:
	UPROPERTY(EditAnywhere, Category = "Quality Level", meta = (ClampMin = "1"))
	int32 MaxActiveMorphs = 0;
};
