// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AnimationBudgetBlueprintLibrary.generated.h"

struct FAnimationBudgetAllocatorParameters;

/**
 * Function library to expose the budget allocator to Blueprints
 */
UCLASS(meta = (ScriptName = "AnimationBudget"))
class UAnimationBudgetBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

	/**
	 * Enable/disable the animation budgeting system.
	 * Note that the system can also be disabled globally via CVar, which overrides this setting.
	 */
	UFUNCTION(BlueprintCallable, Category = "Animation Budget", meta=(WorldContext="WorldContextObject"))
	static void EnableAnimationBudget(UObject* WorldContextObject, bool bEnabled);

	/**
	 * Set the parameters of the animation budgeting system.
	 * Note that the parameters can also be set globally via CVar.
	 */
	UFUNCTION(BlueprintCallable, Category = "Animation Budget", meta=(WorldContext="WorldContextObject"))
	static void SetAnimationBudgetParameters(UObject* WorldContextObject, const FAnimationBudgetAllocatorParameters& InParameters);
};
