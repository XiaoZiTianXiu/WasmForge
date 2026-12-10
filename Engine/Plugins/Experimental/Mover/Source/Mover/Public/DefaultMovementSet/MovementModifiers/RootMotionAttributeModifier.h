// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "RootMotionModifier.h"
#include "RootMotionAttributeModifier.generated.h"

#define UE_API MOVER_API

/** Per-activation state for URootMotionAttributeModifierLogic. */
USTRUCT(BlueprintType)
struct FRootMotionAttributeModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FRootMotionAttributeModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FRootMotionAttributeModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** If true, root motion rotation is projected onto the movement plane defined by the up direction. Otherwise it's taken as is. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bConstrainWorldRotToMovementPlane = true;

	// What the mesh attribute held when this substep was first simulated, for replaying it in a resimulation, when the mesh no longer
	// matches. Neither replicated nor compared.
	bool bDidAttrHaveRootMotionForResim = false;
	FTransform LocalRootMotionForResim;
	FMotionWarpingUpdateContext WarpingContextForResim;
};

template<>
struct TStructOpsTypeTraits<FRootMotionAttributeModifierData> : public TStructOpsTypeTraitsBase2<FRootMotionAttributeModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Root Motion Attribute, as an instanced movement modifier: moves the actor by the root motion its skeletal mesh reports through the
 * RootMotionDelta animation attribute, warped by any root motion montage. Counterpart of FLayeredMove_RootMotionAttribute. Reports
 * Mover_AnimRootMotion_MeshAttribute. Needs a UMoverComponent with a skeletal mesh as its primary visual component, and ends without
 * one. Reads the mesh, so it stays on the game thread.
 */
UCLASS(MinimalAPI, Blueprintable)
class URootMotionAttributeModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API URootMotionAttributeModifierLogic();

	UE_API virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override;
	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;
};

#undef UE_API
