// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXControlConsoleFloatOscillator_Sine.h"


float UDMXControlConsoleFloatOscillator_Sine::GetNormalizedValue_Implementation(float DeltaTime)
{
	CurrentTime += DeltaTime;

	return Amplitude / 2.f * FMath::Sin(CurrentTime * FrequencyHz * PI * 2.f) + Offset;
}
