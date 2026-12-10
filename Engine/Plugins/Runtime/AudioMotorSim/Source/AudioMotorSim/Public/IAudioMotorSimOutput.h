// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/Interface.h"
#include "IAudioMotorSimOutput.generated.h"

struct FAudioMotorSimInputContext;
struct FAudioMotorSimRuntimeContext;

UINTERFACE(MinimalAPI)
class UAudioMotorSimOutput : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class IAudioMotorSimOutput
{
	GENERATED_IINTERFACE_BODY()
	
public:
	virtual void Update(FAudioMotorSimInputContext& Input, FAudioMotorSimRuntimeContext& RuntimeInfo) = 0;

	virtual void StartOutput() = 0;
	virtual void StopOutput() = 0;
};
