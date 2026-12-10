// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/RootMotionAttributeModifier.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AttributesContainer.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "DefaultMovementSet/LayeredMoves/RootMotionAttributeLayeredMove.h"
#include "HAL/IConsoleManager.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RootMotionAttributeModifier)

namespace UE::Mover::Private
{
	static const UE::Anim::FAttributeId RootMotionAttributeModifierAttributeId = { TEXT("RootMotionDelta"), FCompactPoseBoneIndex(0) };

#if !UE_BUILD_SHIPPING
	/** Whether mover.debug.DisableRootMotionAttributes, owned by the layered move, is set. */
	static bool AreRootMotionAttributesDisabled()
	{
		static const IConsoleVariable* DisableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mover.debug.DisableRootMotionAttributes"));
		return DisableCVar && DisableCVar->GetBool();
	}
#endif
}

FRootMotionAttributeModifierData::FRootMotionAttributeModifierData()
{
	DurationMs = -1.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideAll;
}

bool FRootMotionAttributeModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	// The base comparison checks the script struct, so Other is of this type when it passes. The resim cache is local, so not compared.
	return FMovementModifierInstancedData::operator==(Other)
		&& MoveSettings == static_cast<const FRootMotionAttributeModifierData&>(Other).MoveSettings
		&& bConstrainWorldRotToMovementPlane == static_cast<const FRootMotionAttributeModifierData&>(Other).bConstrainWorldRotToMovementPlane;
}

void FRootMotionAttributeModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);
	Ar << bConstrainWorldRotToMovementPlane;
}

URootMotionAttributeModifierLogic::URootMotionAttributeModifierLogic()
{
	SetInstancedDataType(FRootMotionAttributeModifierData::StaticStruct());
}

void URootMotionAttributeModifierLogic::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	InOutTags.AddTag(Mover_AnimRootMotion_MeshAttribute);
}

bool URootMotionAttributeModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FRootMotionAttributeModifierData& Data = AccessExecutionData<FRootMotionAttributeModifierData>();
	const FMoverTimeStep& TimeStep = Params.TimeStep;

	const UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	if (!MoverComp)
	{
		// The attribute is read from the component's mesh, so without one this activation can never contribute. End it rather than
		// leaving it active indefinitely.
		Data.DurationMs = 0.0;
		return false;
	}

#if !UE_BUILD_SHIPPING
	if (UE::Mover::Private::AreRootMotionAttributesDisabled())
	{
		return false;
	}
#endif

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;

	bool bDidAttrHaveRootMotion = false;
	FTransform LocalRootMotion;
	bool bHasValidWarpingContext = false;
	FMotionWarpingUpdateContext WarpingContext;

	if (!TimeStep.bIsResimulating)
	{
		const USkeletalMeshComponent* Mesh = Cast<const USkeletalMeshComponent>(MoverComp->GetPrimaryVisualComponent());
		if (!Mesh)
		{
			// As without a component: nothing to read the attribute from, so end rather than staying active indefinitely.
			Data.DurationMs = 0.0;
			return false;
		}

		// Only right when the mesh ticks in step with the simulation. A fixed-tick simulation would need the attribute to accumulate.
		if (const FTransformAnimationAttribute* RootMotionAttribute = Mesh->GetCustomAttributes().Find<FTransformAnimationAttribute>(UE::Mover::Private::RootMotionAttributeModifierAttributeId))
		{
			LocalRootMotion = RootMotionAttribute->Value;
			LocalRootMotion.SetScale3D(FVector::OneVector);
			bDidAttrHaveRootMotion = true;
		}

		// Follow along with any root motion montage.
		const FAnimMontageInstance* RootMotionMontageInstance = bDidAttrHaveRootMotion && Mesh->GetAnimInstance() ? Mesh->GetAnimInstance()->GetRootMotionMontageInstance() : nullptr;
		if (RootMotionMontageInstance)
		{
			WarpingContext.DeltaSeconds = DeltaSeconds;
			WarpingContext.Animation = RootMotionMontageInstance->Montage;
			WarpingContext.CurrentPosition = RootMotionMontageInstance->GetPosition();
			WarpingContext.PreviousPosition = RootMotionMontageInstance->GetPreviousPosition();
			WarpingContext.Weight = RootMotionMontageInstance->GetWeight();
			WarpingContext.PlayRate = RootMotionMontageInstance->Montage->RateScale * RootMotionMontageInstance->GetPlayRate();
			bHasValidWarpingContext = true;
		}

		Data.bDidAttrHaveRootMotionForResim = bDidAttrHaveRootMotion;
		Data.LocalRootMotionForResim = LocalRootMotion;
		Data.WarpingContextForResim = bHasValidWarpingContext ? WarpingContext : FMotionWarpingUpdateContext();
	}
	else
	{
		bDidAttrHaveRootMotion = Data.bDidAttrHaveRootMotionForResim;
		LocalRootMotion = Data.LocalRootMotionForResim;
		bHasValidWarpingContext = Data.WarpingContextForResim.Animation != nullptr;
		WarpingContext = Data.WarpingContextForResim;
	}

	if (!bDidAttrHaveRootMotion)
	{
		return false;
	}

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	// Outside a montage, root motion yields to jumping and falling (Mover_SkipAnimRootMotion), so they keep air control.
	const FCharacterDefaultInputs* CharacterInputs = Params.StartingState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!bHasValidWarpingContext
		&& ((CharacterInputs && CharacterInputs->bIsJumpJustPressed) || MoverComp->HasGameplayTagInState(Params.StartingState.SyncState, Mover_SkipAnimRootMotion, false)))
	{
		return false;
	}

	// The sync state's transform rather than the actor's, which may lag behind it, as in an async physics simulation.
	const FTransform SimActorTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());
	FTransform WorldSpaceRootMotion = MoverComp->ConvertLocalRootMotionToWorld(LocalRootMotion, DeltaSeconds, &SimActorTransform, bHasValidWarpingContext ? &WarpingContext : nullptr);

	if (Data.bConstrainWorldRotToMovementPlane)
	{
		// The up direction is the locked axis, so the rotated forward direction is projected onto the movement plane.
		const FMatrix ConstrainedRotation = FRotationMatrix::MakeFromZX(UE::Mover::MoveProposerUtils::GetUpDirection(Params.SimContext), WorldSpaceRootMotion.GetRotation().GetForwardVector());
		WorldSpaceRootMotion.SetRotation(ConstrainedRotation.ToQuat());
	}

	OutProposedMove = FProposedMove();
	OutProposedMove.MixMode = Data.MoveSettings.MixMode;

	if (DeltaSeconds > UE_SMALL_NUMBER)
	{
		// The rotation is taken as a world-space delta, as by the layered move and the anim root motion modifier, which matches Mover's
		// actor-frame angular velocity while the actor is upright.
		OutProposedMove.LinearVelocity = WorldSpaceRootMotion.GetTranslation() / DeltaSeconds;
		const FQuat ShortestArcRootRotation = WorldSpaceRootMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
		OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(ShortestArcRootRotation.ToRotationVector() / DeltaSeconds);
	}

	return true;
}

void URootMotionAttributeModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FRootMotionAttributeModifierData>().MoveSettings);
}

uint8 URootMotionAttributeModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FRootMotionAttributeModifierData>().MoveSettings.Priority;
}
