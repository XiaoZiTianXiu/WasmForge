// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "HAL/Platform.h"
#include "Math/MathFwd.h"

namespace UE::Dataflow::Sampler
{
	float FRandom(const FVector InPosition, float InRandomMin, float InRandomMax, const int32 InSeed);

	FVector VRandom(const FVector InPosition, float InRandomMin, float InRandomMax, const int32 InSeed);

	float SPerlinNoise(const FVector& InPosition);

	FVector VPerlinNoise(const FVector& InPosition);

	float fBm(const FVector InPoisition, const float InAmplitude, const float InFrequency, const FVector& InOffset, const int32 InOctaves, const float InLacunarity, const float InGain);

	FVector VfBm(const FVector InPoisition, const float InAmplitude, const float InFrequency, const FVector& InOffset, const int32 InOctaves, const float InLacunarity, const float InGain);

	float Turbulence(const FVector InPoisition, const float InAmplitude, const float InFrequency, const FVector& InOffset, const int32 InOctaves, const float InLacunarity, const float InGain);

	float Remap(float Value, const float OriginalMin, const float OriginalMax, const float NewMin, const float NewMax, const float Power, const bool bClamp);
}
