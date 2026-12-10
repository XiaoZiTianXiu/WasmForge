// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "ChaosBlueprintLibrary.generated.h"

class UChaosEventRelay;

UCLASS()
class UChaosBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "Physics Object")
	static const UChaosEventRelay* GetEventRelayFromContext(UObject* ContextObject);
};