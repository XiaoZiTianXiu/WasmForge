// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "AutomatedPerfTestSubsystem.generated.h"

/**
 * 
 */
UCLASS(MinimalAPI)
class UAutomatedPerfTestSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

	UFUNCTION(BlueprintCallable, Category="Automated Perf Testing")
	static FString GetTestID();
	
};
