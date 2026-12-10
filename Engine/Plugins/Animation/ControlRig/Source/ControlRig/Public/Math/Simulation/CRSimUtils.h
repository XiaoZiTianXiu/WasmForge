// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API CONTROLRIG_API

class FCRSimUtils
{
public:

	static UE_API void ComputeWeightsFromMass(float MassA, float MassB, float& OutWeightA, float& OutWeightB);
};

#undef UE_API
