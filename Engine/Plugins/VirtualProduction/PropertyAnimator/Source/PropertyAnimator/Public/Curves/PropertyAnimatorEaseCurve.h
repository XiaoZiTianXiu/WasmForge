// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Curves/CurveFloat.h"
#include "PropertyAnimatorEaseCurve.generated.h"

/** Base class for property animator easing curves (0-1) */
UCLASS(MinimalAPI)
class UPropertyAnimatorEaseCurve : public UCurveFloat
{
	GENERATED_BODY()
};
