// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "UAFScaledDeltaTimeDataSource.generated.h"

/**
 * Data source holding the delta time of the UAF Control Rig node that runs a rig, scaled by the play rates above that node.
 * A rig advances at the clock delta time by default, and the node registers this only for rigs that read it through
 * FRigUnit_UAFControlRigGetScaledDeltaTime.
 */
UCLASS(MinimalAPI)
class UUAFScaledDeltaTimeDataSource : public UObject
{
	GENERATED_BODY()

public:
	// Data source registry key for this type
	static UAFCONTROLRIG_API const FName Key;

	float GetScaledDeltaTime() const
	{
		return ScaledDeltaTime;
	}

	void SetScaledDeltaTime(float InScaledDeltaTime)
	{
		ScaledDeltaTime = InScaledDeltaTime;
	}

private:
	float ScaledDeltaTime = 0.0f;
};
