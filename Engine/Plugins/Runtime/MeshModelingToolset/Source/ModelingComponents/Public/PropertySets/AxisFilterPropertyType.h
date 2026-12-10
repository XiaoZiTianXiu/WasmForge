// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AxisFilterPropertyType.generated.h"


USTRUCT(BlueprintType)
struct FModelingToolsAxisFilter
{
	GENERATED_BODY()

	/** X Axis */
	UPROPERTY(EditAnywhere, Category = AxisFilters, meta = (DisplayName = "X"))
	bool bAxisX = true;

	/** Y Axis */
	UPROPERTY(EditAnywhere, Category = AxisFilters, meta = (DisplayName = "Y"))
	bool bAxisY = true;

	/** Z Axis */
	UPROPERTY(EditAnywhere, Category = AxisFilters, meta = (DisplayName = "Z"))
	bool bAxisZ = true;


	// helper functions

	bool AnyAxisFiltered() const { return bAxisX == false || bAxisY == false || bAxisZ == false; }
};
