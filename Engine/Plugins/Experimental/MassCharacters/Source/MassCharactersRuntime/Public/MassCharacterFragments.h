// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InstanceDataTypes.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "MassCharacterTypes.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "MassSkinnedMeshRepresentationTypes.h"

#include "MassCharacterFragments.generated.h"

class UMassCharacterSignificanceHandler;
class UMassCharacterAnimationHandler;
class UMassCharacterGridFilter;
class UMassCharacterVisualizationHandler;

/** Stores the last server-authoritative transform received via replication.
 *  Written by the client bubble handler. Read by UMassCharacterSmoothReplicationTransformProcessor
 *  to drive smooth interpolation of FTransformFragment. */
USTRUCT()
struct FMassCharacterReplicatedTransformFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FVector ReplicatedLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	FVector ExtrapolatedLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	FVector TargetInterpolatedLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	float LastMoveSpeed = 0;
	
	UPROPERTY(Transient)
	FTransform CurrentInterpolatedTransform = FTransform::Identity;

	UPROPERTY(Transient)
	FVector LocalVelocity = FVector::ZeroVector;

	UPROPERTY(Transient)
	float ReplicatedYaw = 0.f; // degrees
};

USTRUCT()
struct FMassCharacterInterpolationParameters : public FMassConstSharedFragment
{
	GENERATED_BODY()

	FMassCharacterInterpolationParameters() = default;

	// These mirror the ones in UMassCharacterInterpolationTrait
	UPROPERTY(Transient)
	float ExtrapolatedPositionLerpSpeed = 0;

	UPROPERTY(Transient)
	float ChaseSpeedMultiplier = 0;

	UPROPERTY(Transient)
	float RotationLerpSpeed = 0;

	UPROPERTY(Transient)
	bool bOrientTowardMovement = false;
};

USTRUCT()
struct FMassCharacterInstancedAnimationFragment : public FMassFragment
{
	GENERATED_BODY()

	/** AutoPlay sequence index — always consumed on ISKM layer 0. */
	UPROPERTY(Transient)
	uint8 AnimationIndex = 0;

	/** BlendSpace layers — each entry targets an ISKM layer via LayerIndex. */
	UPROPERTY(Transient)
	TArray<FMassBlendSpaceLayerData> BlendSpaceLayers;

	/** Manual layers — each entry targets an ISKM layer via LayerIndex. */
	UPROPERTY(Transient)
	TArray<FMassManualLayerData> ManualLayers;
};

template<>
struct TMassFragmentTraits<FMassCharacterInstancedAnimationFragment> final
{
	enum
	{
		AuthorAcceptsItsNotTriviallyCopyable = true
	};
};

USTRUCT()
struct FMassCharacterVisualizationFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FMassCharacterVisualizationKey VisualizationData;

	UPROPERTY(Transient)
	FSkinnedMeshInstanceVisualizationDescHandle VisualizationHandle;
};

template<>
struct TMassFragmentTraits<FMassCharacterVisualizationFragment> final
{
	enum
	{
		AuthorAcceptsItsNotTriviallyCopyable = true
	};
};

USTRUCT()
struct FMassCharacterInstancedVisualizationParameters : public FMassConstSharedFragment
{
	GENERATED_BODY()

	FMassCharacterInstancedVisualizationParameters() = default;
	
	UPROPERTY(Transient)
	TWeakObjectPtr<UMassCharacterVisualizationHandler> VisualizationLookupObject;

	UPROPERTY(Transient)
	float TimeToInterpolateTowardPawnSeconds = 0.0f;

	UPROPERTY(Transient)
	FTransform LocalVisualizationTransform = FTransform::Identity;
};

USTRUCT()
struct FMassCharacterInstancedAnimationParameters : public FMassConstSharedFragment
{
	GENERATED_BODY()

	FMassCharacterInstancedAnimationParameters() = default;
	
	UPROPERTY(Transient)
	TWeakObjectPtr<UMassCharacterAnimationHandler> AnimationSelectorObject;
};

USTRUCT()
struct FMassCharacterPawnReplicationFilterFragment : public FMassFragment
{
	GENERATED_BODY()

	FMassCharacterPawnReplicationFilterFragment() = default;
	bool IsValid() const { return NetRefHandle.IsValid(); }
	
	UE::Net::FNetRefHandle NetRefHandle = UE::Net::FNetRefHandle();
	uint32 OwningConnectionId = 0;
	TMap<uint32 /*ClientConnectionId*/, double> PawnSpawnTime;

	// Owner capsule (cm), captured at registration. Drives Z lift and angular-size compensation.
	float CapsuleHalfHeight = 0.f;
	float CapsuleRadius = 0.f;

	// Calculated for this frame
	UPROPERTY(Transient)
	float EntitySignificance = 0.0f;
};

template<>
struct TMassFragmentTraits<FMassCharacterPawnReplicationFilterFragment> final
{
	enum
	{
		AuthorAcceptsItsNotTriviallyCopyable = true
	};
};

USTRUCT()
struct FMassCharacterPawnReplicationFilterSharedFragment : public FMassSharedFragment
{
	GENERATED_BODY()

	FMassCharacterPawnReplicationFilterSharedFragment() = default;

	// These mirror the ones in UMassCharacterSelectivePawnReplicationTrait

	UPROPERTY(Transient)
	uint32 MinPawnsPerClient = 1;

	UPROPERTY(Transient)
	uint32 MaxPawnsPerClient = 1;

	UPROPERTY(Transient)
	float MinReplicatedTimeSeconds = 0;

	UPROPERTY(Transient)
	uint32 ProximityReplicateCount = 0;

	UPROPERTY(Transient)
	float ProximityReplicateDistance = 0.f;

	UPROPERTY(Transient)
	TWeakObjectPtr<UMassCharacterSignificanceHandler> SignificanceCalculator;

	// Cvar prefix bound to this archetype. Used by the replication filter processor to look up
	// per-client overrides via UMassCharacterSubsystem::TryGetClientConfig.
	FName CVarPrefix;

	// When true, an opted-in client config is required for selective filtering; otherwise this
	// archetype force-replicates every entity to that connection (bypass mode).
	bool bRequiresClientOptIn = false;
};


