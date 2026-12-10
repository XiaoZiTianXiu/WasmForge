// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/GameInstance.h"

#include "TestGameInstance.generated.h"

#define UE_API CQTEST_API

UCLASS(MinimalAPI, config=Game, transient, BlueprintType, Blueprintable)
class UTestGameInstance : public UGameInstance
{
	GENERATED_UCLASS_BODY()

public:
	UE_API void InitializeForTest(UWorld& InWorld);
};

#undef UE_API
