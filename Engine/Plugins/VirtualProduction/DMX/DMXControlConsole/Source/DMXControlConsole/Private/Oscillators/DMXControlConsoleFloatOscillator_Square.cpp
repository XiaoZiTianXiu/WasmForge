// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXControlConsoleFloatOscillator_Square.h"


float UDMXControlConsoleFloatOscillator_Square::GetNormalizedValue_Implementation(float DeltaTime)
{
	CurrentTime += DeltaTime;


	const float Output = CurrentTime * FrequencyHz;

	if (Output - (int)Output < 0.5) 
	{
		return Amplitude / 2.f + Offset;
	}
	else 
	{
		return -Amplitude / 2.f + Offset;
	}
}
