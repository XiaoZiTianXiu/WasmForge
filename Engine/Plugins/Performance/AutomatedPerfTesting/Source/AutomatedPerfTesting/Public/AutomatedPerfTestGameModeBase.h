// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AutomatedPerfTestInterface.h"
#include "GameFramework/GameModeBase.h"
#include "AutomatedPerfTestGameModeBase.generated.h"

/**
 * 
 */
UCLASS(Blueprintable)
class AUTOMATEDPERFTESTING_API AAutomatedPerfTestGameModeBase : public AGameModeBase, public IAutomatedPerfTestInterface
{
		GENERATED_BODY()
	
public:

//~ Begin IAutomatedPerfTestInterface	
	UFUNCTION(BlueprintCallable, BlueprintImplementableEvent, Category="Automated Perf Test")
	void SetupTest(); virtual void SetupTest_Implementation();

	UFUNCTION(BlueprintCallable, BlueprintImplementableEvent, Category="Automated Perf Test")
	void TeardownTest(); virtual void TeardownTest_Implementation();

	UFUNCTION(BlueprintCallable, BlueprintImplementableEvent, Category="Automated Perf Test")
	void RunTest(); virtual void RunTest_Implementation();

	UFUNCTION(BlueprintCallable, BlueprintImplementableEvent, Category="Automated Perf Test")
	void Exit(); virtual void Exit_Implementation();
//~ End IAutomatedPerfTestInterface

	
};
