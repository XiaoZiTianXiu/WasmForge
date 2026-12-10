// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MotorSimOutputMotoSynth.h"
#include "AudioMotorSimTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MotorSimOutputMotoSynth)

void UMotorSimOutputMotoSynth::Update(FAudioMotorSimInputContext& Input, FAudioMotorSimRuntimeContext& RuntimeInfo)
{
	float MinRpm, MaxRpm;
	GetRPMRange(MinRpm, MaxRpm);

	if (!FMath::IsNearlyEqual(MinRpm, MaxRpm, KINDA_SMALL_NUMBER))
	{
		const float RpmLog = Audio::GetLogFrequencyClamped(RuntimeInfo.Rpm, { 0.0f, 1.0f }, { MinRpm, MaxRpm });

		SetRPM(RpmLog, Input.DeltaTime);
	}
}

void UMotorSimOutputMotoSynth::StartOutput()
{
	Start();
}
void UMotorSimOutputMotoSynth::StopOutput()
{
	Stop();
}

