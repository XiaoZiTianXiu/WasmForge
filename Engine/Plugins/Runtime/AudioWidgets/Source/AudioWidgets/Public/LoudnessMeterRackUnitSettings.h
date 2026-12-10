// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "LoudnessMeterSettings.h"
#include "Styling/StyleColors.h"

#include "LoudnessMeterRackUnitSettings.generated.h"

USTRUCT()
struct FLoudnessMetricDisplayOptions : public FLoudnessMeterDisplayOptions
{
	GENERATED_BODY()
};

USTRUCT()
struct FLoudnessMeterRackUnitSettings : public FLoudnessMeterSettings
{
	GENERATED_BODY()
};
