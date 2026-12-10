// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "UObject/ObjectMacros.h"

#include "AxFImporterOptions.generated.h"

UCLASS(config = Engine, defaultconfig)
class AXFIMPORTER_API UAxFImporterOptions : public UObject
{
	GENERATED_UCLASS_BODY()

public:

	// hidden properties
	UPROPERTY(config, meta = (DisplayName = "Meters per scene unit", ToolTip = "The conversion ratio between meters and scene units for materials.",
	                          ClampMin = 0.01, ClampMax = 1000))
	float MetersPerSceneUnit;
};
