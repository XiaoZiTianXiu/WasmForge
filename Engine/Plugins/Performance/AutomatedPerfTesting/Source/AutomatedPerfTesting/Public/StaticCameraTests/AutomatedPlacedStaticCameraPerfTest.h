// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "StaticCameraTests/AutomatedStaticCameraPerfTestBase.h"
#include "UObject/Object.h"
#include "Templates/SubclassOf.h"
#include "Engine/EngineTypes.h"
#include "AutomatedPlacedStaticCameraPerfTest.generated.h"

#define UE_API AUTOMATEDPERFTESTING_API

UCLASS(MinimalAPI)
class UAutomatedPlacedStaticCameraPerfTest : public UAutomatedStaticCameraPerfTestBase
{
	GENERATED_BODY()

public:
	UE_API virtual TArray<ACameraActor*> GetMapCameraActors() override;
};

#undef UE_API
