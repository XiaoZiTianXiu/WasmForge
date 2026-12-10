// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Curves/RichCurve.h"
#include "Math/MathFwd.h"

#include "CameraSingleCurve.generated.h"

#define UE_API GAMEPLAYCAMERAS_API

USTRUCT()
struct FCameraSingleCurve
{
	GENERATED_BODY()

	UPROPERTY(meta=(PythonReadWrite))
	FRichCurve Curve;

	UE_API float GetValue(float InTime) const;
	UE_API bool HasAnyData() const;
};

#undef UE_API
