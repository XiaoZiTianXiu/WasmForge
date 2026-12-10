// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/GloballyUniqueHandleBase.h"
#include "GameplayAbilitySpecHandle.generated.h"

#define UE_API GAMEPLAYABILITIES_API

/** Handle that points to a specific granted ability. These are globally unique */
USTRUCT(BlueprintType)
struct FGameplayAbilitySpecHandle : public FGloballyUniqueHandleBase
{
	GENERATED_USTRUCT_BODY()

	// Implement all of the standard Handle operations (IsValid, Invalidate, GetTypeHash, ToString, Comparison Ops) 
	UE_DECLARE_GLOBALLY_UNIQUE_HANDLE(FGameplayAbilitySpecHandle)

	/** Sets this handle to a new valid value. Invoked from FGameplayAbilitySpec's constructor. */
	UE_API void GenerateNewHandle();

private:
	/**
	 * Absorbs the legacy int32 "Handle" tag in assets saved before this struct rebased on
	 * FGloballyUniqueHandleBase (uint64 HandleValue). Never read at runtime; the runtime
	 * value lives on the inherited HandleValue.
	 */
	UPROPERTY(meta=(DeprecatedProperty))
	int32 Handle_DEPRECATED = INDEX_NONE;
};

#undef UE_API
