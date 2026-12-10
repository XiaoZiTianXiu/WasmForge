// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassCharacterClientConfig.generated.h"

/**
 * Per-client tuning values for selective pawn replication. Pushed from each client
 * to the server via UMassCharacterClientConfigComponent::Server_SetConfig and stored
 * per-(PlayerController, archetype prefix) on UMassCharacterSubsystem.
 *
 * Defaults match UMassCharacterSelectivePawnReplicationTrait defaults so a freshly
 * default-constructed config matches "no override" behavior.
 */
USTRUCT()
struct FMassCharacterClientConfig
{
	GENERATED_BODY()

	UPROPERTY()
	int32 MinPawnsPerClient = 10;

	UPROPERTY()
	int32 MaxPawnsPerClient = 20;

	UPROPERTY()
	float MinReplicatedTimeSeconds = 5.0f;

	UPROPERTY()
	int32 ProximityReplicateCount = 0;

	UPROPERTY()
	float ProximityReplicateDistance = 500.f;

	UPROPERTY()
	bool bOptedIn = false;

	/** Bit i indicates field i in FMassCharacterCVarRegistry::GetFields() carries a client-side
	 *  explicit override. Cleared bits mean "client is at constructor default; use the trait
	 *  fallback on the server." */
	UPROPERTY()
	uint8 SetFieldsMask = 0;
};

/**
 * Per-trait declaration: the cvar prefix this archetype binds to, and the server-side
 * clamp ranges applied to client-reported values to prevent DoS or misconfiguration.
 *
 * Empty prefix (NAME_None) registers the global cvar set under "mass.characters.*".
 * A non-empty prefix scopes cvars under "mass.characters.<Prefix>.*" so different
 * archetype families can be tuned independently.
 *
 * Multiple traits sharing the same prefix share the same cvars. If they declare
 * different clamp ranges, last-write-wins on the registry entry.
 */
USTRUCT()
struct FMassCharacterClientConfigBindings
{
	GENERATED_BODY()

	// Empty = global cvars (mass.characters.MaxPawnsPerClient).
	// Non-empty = archetype-specific (mass.characters.<Prefix>.MaxPawnsPerClient).
	UPROPERTY(EditAnywhere, Category = ClientConfig)
	FName CVarPrefix;

	/** Mirrors !CVarPrefix.IsNone() for EditCondition (the parser can't call FName methods).
	 *  Kept in sync by the trait's PostLoad / PostEditChangeProperty. */
	UPROPERTY(Transient)
	bool bHasCVarPrefix = false;

	// Ranges only constrain client-reported values when a cvar prefix engages the cvar pipeline.
	// Hidden when CVarPrefix is empty.

	UPROPERTY(EditAnywhere, Category = ClientConfig, meta = (EditCondition = "bHasCVarPrefix", EditConditionHides, HideEditConditionToggle))
	FInt32Interval MinPawnsPerClientRange = FInt32Interval(0, 100);

	UPROPERTY(EditAnywhere, Category = ClientConfig, meta = (EditCondition = "bHasCVarPrefix", EditConditionHides, HideEditConditionToggle))
	FInt32Interval MaxPawnsPerClientRange = FInt32Interval(0, 200);

	UPROPERTY(EditAnywhere, Category = ClientConfig, meta = (EditCondition = "bHasCVarPrefix", EditConditionHides, HideEditConditionToggle))
	FFloatInterval MinReplicatedTimeSecondsRange = FFloatInterval(0.f, 60.f);

	UPROPERTY(EditAnywhere, Category = ClientConfig, meta = (EditCondition = "bHasCVarPrefix", EditConditionHides, HideEditConditionToggle))
	FInt32Interval ProximityReplicateCountRange = FInt32Interval(0, 50);

	UPROPERTY(EditAnywhere, Category = ClientConfig, meta = (EditCondition = "bHasCVarPrefix", EditConditionHides, HideEditConditionToggle))
	FFloatInterval ProximityReplicateDistanceRange = FFloatInterval(0.f, 10000.f);
};
