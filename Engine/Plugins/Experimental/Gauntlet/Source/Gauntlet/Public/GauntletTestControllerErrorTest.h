// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GauntletTestController.h"
#include "GauntletTestControllerErrorTest.generated.h"

#define UE_API GAUNTLET_API

UCLASS(MinimalAPI)
class UGauntletTestControllerErrorTest : public UGauntletTestController
{
	GENERATED_BODY()

protected:

	float			ErrorDelay;
	FString			ErrorType;
	bool			RunOnServer;

	UE_API void	OnInit() override;
	UE_API void	OnTick(float TimeDelta)		override;
};

#undef UE_API
