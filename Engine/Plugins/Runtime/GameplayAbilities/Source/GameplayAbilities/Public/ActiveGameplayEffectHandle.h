// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OwnerUniqueHandleBase.h"
#include "ActiveGameplayEffectHandle.generated.h"

#define UE_API GAMEPLAYABILITIES_API

class UAbilitySystemComponent;

/**
 * This handle is required for things outside of FActiveGameplayEffectsContainer to refer to a specific active GameplayEffect
 *	For example if a skill needs to create an active effect and then destroy that specific effect that it created, it has to do so
 *	through a handle. a pointer or index into the active list is not sufficient. These are not synchronized between clients and server.
 */
USTRUCT(BlueprintType)
struct FActiveGameplayEffectHandle : public FOwnerUniqueHandleBase
{
	GENERATED_BODY()

	// Implement all of the standard Handle operations (IsValid, Invalidate, GetTypeHash, ToString, Comparison Ops) 
	UE_DECLARE_OWNER_UNIQUE_HANDLE(FActiveGameplayEffectHandle, UAbilitySystemComponent)

	/** Construct an invalid handle typically used to indicate failure of a Gameplay Effect to execute */
	FActiveGameplayEffectHandle() = default;

	/**
	 * This constructor has been deprecated since it leaks internal implementation, leaves the Owning ASC undefined,
	 * and it's not always clear what the intent of the caller is.  It's been replaced by two factory functions:
	 * 1. GenerateNewHandle which will give you a valid, properly constructed Handle
	 * 2. GetInstantExecutedHandle which will give you a special handle, deemed to be invalid since it already executed instantly.
	 */
	UE_DEPRECATED(5.8, "Use GenerateNewHandle (for properly constructed, valid handle) or GetInstantExecutedHandle (see comments)")
	FActiveGameplayEffectHandle(int32 InHandle)
	{
		HandleValue = (InHandle == INDEX_NONE) ? 0u : static_cast<uint32>(InHandle);
		bPassedFiltersAndWasExecuted = true;
	}

	/** Generates a new handle, it will be set to successfully applied. It is up to the caller to associate it with an FActiveGameplayEffect. */
	static UE_API FActiveGameplayEffectHandle GenerateNewHandle(UAbilitySystemComponent* OwningComponent);

	/** Get a handle that represents an Instant (non-duration) Gameplay Effect. We use this as a sentinel value for FActiveGameplayEffectHandle
	 * returned from functions where the underlying GE has already completed execution (instantly) and thus cannot be queried further.
	 *
	 * Such a handle has the following rules:
	 * IsValid() unintuitively returns false, as it does not represent an Active Gameplay Effect.
	 * WasSuccessfullyApplied() returns true, as it is assumed this represents the execution of the Instant GE.
	 * GetOwningAbilitySystemComponent() returns an undefined value and should not be relied upon.
	 */
	UE_API static FActiveGameplayEffectHandle GetInstantExecutedHandle();

	/** True if this applied a gameplay effect. This can be true when it is not valid if it applied an instant effect */
	bool WasSuccessfullyApplied() const
	{
		return bPassedFiltersAndWasExecuted;
	}

	/** Returns the ability system component that currently has the ActiveGameplayEffect this handle represents.
	 * Note: If the GameplayEffect has been removed, this will return nullptr regardless of where the ActiveGE was applied. */
	UE_API UAbilitySystemComponent* GetOwningAbilitySystemComponent() const;

	UE_DEPRECATED(5.8, "We no longer use a global TMap to get the Owning ASC. You can remove this function.")
	static void ResetGlobalHandleMap() {}

	UE_DEPRECATED(5.8, "We no longer use a global TMap to get the Owning ASC. You can remove this function.")
	void RemoveFromGlobalMap() {}

private:
	UPROPERTY()
	bool bPassedFiltersAndWasExecuted = false;

	/**
	 * Absorbs the legacy int32 "Handle" tag in assets saved before this struct rebased on
	 * FOwnerUniqueHandleBase (uint32 HandleValue). Never read at runtime; the runtime
	 * value lives on the inherited HandleValue.
	 */
	UPROPERTY(meta=(DeprecatedProperty))
	int32 Handle_DEPRECATED = INDEX_NONE;
};

// Enable PostScriptConstruct (resets transient HandleValue/Owner on BP-default-constructed instances).
// Traits are not inherited from FOwnerUniqueHandleBase, so each derived handle must declare its own.
UE_DECLARE_OWNER_UNIQUE_HANDLE_TRAITS(FActiveGameplayEffectHandle);

#undef UE_API
