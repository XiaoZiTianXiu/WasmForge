// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassCharacterAnimationHandler.h"
#include "MassCharacterClientConfig.h"
#include "MassCharacterVisualizationHandler.h"
#include "MassEntityTraitBase.h"
#include "MassCharacterTypes.h"
#include "MassVisualizationTrait.h"

#include "MassCharacterTraits.generated.h"

class UMassCharacterSignificanceHandler;

#define UE_API MASSCHARACTERSRUNTIME_API

UCLASS(MinimalAPI, meta=(DisplayName="Character Interpolation"))
class UMassCharacterInterpolationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:

	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	// How fast do we converge to the last extrapolated position. Larger values will make positions more precise, but may introduce jittering.
	UPROPERTY(EditAnywhere, Category = Interpolation)
	float ExtrapolatedPositionLerpSpeed = 6;

	// How fast do we make the final interpolated position move toward the converging extrapolated position, when compared to the last replicated speed.
	// This needs to be > 1 to make sure positions converge well even if the character is always moving.
	UPROPERTY(EditAnywhere, Category = Interpolation)
	float ChaseSpeedMultiplier = 1.1f;

	// How fast do we interpolate the final character rotation
	UPROPERTY(EditAnywhere, Category = Interpolation)
	float RotationLerpSpeed = 5;

	// Should we use replicated look direction or orient toward movement?
	UPROPERTY(EditAnywhere, Category = Interpolation)
	bool bOrientTowardMovement = false;
};

/**
 * 
 */
UCLASS(MinimalAPI, meta=(DisplayName="Character Visualization"))
class UMassCharacterVisualizationTrait : public UMassVisualizationTrait
{
	GENERATED_BODY()

	UE_API UMassCharacterVisualizationTrait();
protected:

	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	// Override to warn the user if there are no valid fallback SkinnedMesh entries in LODRepresentation,
	// which would cause visualization to not work.
	UE_API virtual void SanitizeMeshParams(FMassRepresentationParameters& InOutParams,
		const bool bStaticMeshDeterminedInvalid = false,
		const bool bSkinnedMeshDeterminedInvalid = false) const override;

	// Implementation defined object that determines how to locally visualize characters on the client
	UPROPERTY(EditAnywhere, Category = Visualization)
	TSubclassOf<UMassCharacterVisualizationHandler> VisualizationLookupClass;

	// Time to interpolate instanced visualization towards replicated Pawn before the Pawn is made visible
	UPROPERTY(EditAnywhere, Category = Visualization)
	float TimeToInterpolateTowardPawnSeconds = 0.5f;

	// Extra "local" transform to be applied to the visualization instance
	// (corresponds to local transform of the source Character mesh)
	UPROPERTY(EditAnywhere, Category = Visualization)
	FTransform LocalVisualizationTransform = FTransform::Identity;
};


/**
 * 
 */
UCLASS(MinimalAPI, meta=(DisplayName="Character Instanced Animation"))
class UMassCharacterInstancedAnimationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:

	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	// Implementation defined object that determines how to select an animation to replicate for each character
	UPROPERTY(EditAnywhere, Category = Animation)
	TSubclassOf<UMassCharacterAnimationHandler> AnimationSelectorClass;
};

/**
 * 
 */
UCLASS(MinimalAPI, meta=(DisplayName="Character Selective Pawn Replication"))
class UMassCharacterSelectivePawnReplicationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	const FMassCharacterClientConfigBindings& GetConfigBindings() const { return ConfigBindings; }
	bool RequiresClientOptIn() const { return bRequiresClientOptIn; }

	/** Snapshots the trait's authored tuning values into the FMassCharacterClientConfig shape used
	 *  to seed the cvar registry; bOptedIn always starts false (clients explicitly opt in). */
	FMassCharacterClientConfig MakeInitialClientConfig() const
	{
		FMassCharacterClientConfig Config;
		Config.MinPawnsPerClient         = static_cast<int32>(MinPawnsPerClient);
		Config.MaxPawnsPerClient         = static_cast<int32>(MaxPawnsPerClient);
		Config.MinReplicatedTimeSeconds  = MinReplicatedTimeSeconds;
		Config.ProximityReplicateCount   = static_cast<int32>(ProximityReplicateCount);
		Config.ProximityReplicateDistance= ProximityReplicateDistance;
		Config.bOptedIn = false;
		return Config;
	}

protected:

	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
	UE_API virtual void PostLoad() override;

#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	// Minimum count of replicated pawns per client. Used when the client hasn't reported its own
	// value via the cvar config.
	UPROPERTY(EditAnywhere, Category = Replication)
	uint32 MinPawnsPerClient = 10;

	// Maximum count of replicated pawns for each client at any given time
	UPROPERTY(EditAnywhere, Category = Replication)
	uint32 MaxPawnsPerClient = 20;

	// Minimum time a replicated Pawn will remain replicated to a given client (except if max count is reached)
	UPROPERTY(EditAnywhere, Category = Replication)
	float MinReplicatedTimeSeconds = 5.0f;

	// Closest N entities within ProximityReplicateDistance from any pawn on the connection are force-replicated
	// regardless of significance. Capped at MaxPawnsPerClient - MinPawnsPerClient (never displaces Min). 0 = disabled.
	UPROPERTY(EditAnywhere, Category = Replication)
	uint32 ProximityReplicateCount = 0;

	// Distance ceiling (cm) for ProximityReplicateCount.
	UPROPERTY(EditAnywhere, Category = Replication, meta = (EditCondition = "ProximityReplicateCount > 0"))
	float ProximityReplicateDistance = 500.f;

	// Implementation defined object that determines how to calculate replication significance
	UPROPERTY(EditAnywhere, Instanced, Category = Replication)
	TObjectPtr<UMassCharacterSignificanceHandler> SignificanceCalculator;

	// When true, selective filtering applies only to clients that report OptIn=1 via the cvar
	// config; other connections get full pawn replication.
	UPROPERTY(EditAnywhere, Category = Replication)
	bool bRequiresClientOptIn = false;

	// Cvar prefix for this archetype's per-client tuning, plus server-side clamp ranges for the
	// values the client reports. Empty prefix shares the global cvars.
	UPROPERTY(EditAnywhere, Category = Replication)
	FMassCharacterClientConfigBindings ConfigBindings;
};

#undef UE_API
