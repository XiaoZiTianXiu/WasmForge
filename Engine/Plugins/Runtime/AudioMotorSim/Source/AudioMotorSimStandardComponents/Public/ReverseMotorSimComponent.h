// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IAudioMotorSim.h"
#include "ReverseMotorSimComponent.generated.h"

// Scales engine friction when reversing
UCLASS(ClassGroup = "AudioMotorSim", meta = (BlueprintSpawnableComponent))
class UReverseMotorSimComponent : public UAudioMotorSimComponent
{
	GENERATED_BODY()
	
public:
	// How much to scale engine friction by when reversing
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reverse", Meta=(ClampMin="0.0"))
	float ReverseEngineResistanceModifier = 1.f;
	
	virtual void Update(FAudioMotorSimInputContext& Input, FAudioMotorSimRuntimeContext& RuntimeInfo) override;
};
