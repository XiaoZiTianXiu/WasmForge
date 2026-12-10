// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyAnimatorShared.h"
#include "PropertyAnimatorWaveParameters.generated.h"

USTRUCT()
struct FPropertyAnimatorWaveParameters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Wave")
	double Amplitude = 1.0;

	UPROPERTY(EditAnywhere, Category="Wave")
	double Frequency = 1.0;

	UPROPERTY(EditAnywhere, Category="Wave")
	double OffsetX = 0.0;

	UPROPERTY(EditAnywhere, Category="Wave")
	double OffsetY = 0.0;

	UPROPERTY(EditAnywhere, Category="Wave")
	EPropertyAnimatorWaveFunction WaveFunction  = EPropertyAnimatorWaveFunction::Sine;
};
