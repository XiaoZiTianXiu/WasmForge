// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "HLODBlueprintLibrary.generated.h"

class AActor;

UCLASS(MinimalAPI)
class UWorldPartitionHLODBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

	UFUNCTION(BlueprintCallable, Category="HLOD")
	static bool BuildHLODForActors(const TArray<AActor*>& InActors);

	UFUNCTION(BlueprintCallable, Category="HLOD")
	static bool BuildHLODForVolume(const FBox& InBox);
};