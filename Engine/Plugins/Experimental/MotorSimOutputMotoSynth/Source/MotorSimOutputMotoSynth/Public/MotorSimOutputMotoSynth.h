// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAudioMotorSimOutput.h"
#include "SynthComponents/SynthComponentMoto.h"
#include "MotorSimOutputMotoSynth.generated.h"

#define UE_API MOTORSIMOUTPUTMOTOSYNTH_API

UCLASS(MinimalAPI, ClassGroup = Synth, meta = (BlueprintSpawnableComponent))
class	UMotorSimOutputMotoSynth : public USynthComponentMoto, public IAudioMotorSimOutput
{
	GENERATED_BODY()

	virtual ~UMotorSimOutputMotoSynth() override = default;
	
public:
	UE_API virtual void Update(FAudioMotorSimInputContext& Input, FAudioMotorSimRuntimeContext& RuntimeInfo) override;

	UE_API virtual void StartOutput() override;
	UE_API virtual void StopOutput() override;
};

#undef UE_API
