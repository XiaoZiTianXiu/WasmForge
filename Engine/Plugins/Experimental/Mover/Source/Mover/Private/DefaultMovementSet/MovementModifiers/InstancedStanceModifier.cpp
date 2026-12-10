// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/InstancedStanceModifier.h"

#include "Components/CapsuleComponent.h"
#include "DefaultMovementSet/CharacterMoverComponent.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "DefaultMovementSet/Settings/StanceSettings.h"
#include "GameFramework/Pawn.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverComponent.h"
#include "MoverLog.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InstancedStanceModifier)

bool FStanceModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	return ActiveStance == static_cast<const FStanceModifierData&>(Other).ActiveStance;
}

void FStanceModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);
	Ar << ActiveStance;
}

UStanceModifierLogic::UStanceModifierLogic()
{
	SetInstancedDataType(FStanceModifierData::StaticStruct());
}

void UStanceModifierLogic::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	// TODO: Eventually add other stance tags here like prone
	InOutTags.AddTag(Mover_IsCrouching);
}

void UStanceModifierLogic::OnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	if (!MoverComp)
	{
		return;
	}

	FStanceModifierData& Data = AccessExecutionData<FStanceModifierData>();

	const UStanceSettings* StanceSettings = MoverComp->FindSharedSettings<UStanceSettings>();
	const UCapsuleComponent* CapsuleComponent = Cast<UCapsuleComponent>(MoverComp->GetUpdatedComponent());
	if (!StanceSettings || !CapsuleComponent)
	{
		return;
	}

	const float OldHalfHeight = CapsuleComponent->GetScaledCapsuleHalfHeight();
	float NewHalfHeight = 0.0f;
	float NewEyeHeight = 0.0f;

	switch (Data.ActiveStance)
	{
	default:
	case EStanceMode::Crouch:
		NewHalfHeight = StanceSettings->CrouchHalfHeight;
		NewEyeHeight = StanceSettings->CrouchedEyeHeight;
		break;

	case EStanceMode::Prone:
		// Prone isn't implemented, so apply no state and end the activation.
		UE_LOGF(LogMover, Warning, "Stance got into prone stance - That stance is not currently implemented.");
		Data.DurationMs = 0.0;
		return;
	}

	AdjustCapsule(MoverComp, OldHalfHeight, NewHalfHeight, NewEyeHeight);
	ApplyMovementSettings(MoverComp, Data.ActiveStance);
}

void UStanceModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	if (!MoverComp)
	{
		return;
	}

	const UCapsuleComponent* CapsuleComponent = Cast<UCapsuleComponent>(MoverComp->GetUpdatedComponent());
	const UCapsuleComponent* OriginalCapsule = UMovementUtils::GetOriginalComponentType<UCapsuleComponent>(MoverComp->GetOwner());
	if (CapsuleComponent && OriginalCapsule)
	{
		// Activation resizes the capsule for any owner, so restore it for any owner. Eye height only applies to pawns, and
		// AdjustCapsule skips it otherwise.
		const APawn* OwnerCDOAsPawn = Cast<APawn>(MoverComp->GetOwner()->GetClass()->GetDefaultObject());
		const float RestoredEyeHeight = OwnerCDOAsPawn ? OwnerCDOAsPawn->BaseEyeHeight : 0.0f;
		AdjustCapsule(MoverComp, CapsuleComponent->GetScaledCapsuleHalfHeight(), OriginalCapsule->GetScaledCapsuleHalfHeight(), RestoredEyeHeight);
	}

	// Restores the CDO's values, so it's harmless if activation applied nothing.
	RevertMovementSettings(MoverComp);
}

void UStanceModifierLogic::OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params)
{
	// TODO: Check for different inputs/state here and manage swapping between stances - use AdjustCapsule and Apply/Revert movement settings.

	// Prone isn't implemented, so an activation that got into that stance ends itself.
	FStanceModifierData& Data = AccessExecutionData<FStanceModifierData>();
	if (Data.ActiveStance == EStanceMode::Prone)
	{
		UE_LOGF(LogMover, Warning, "Stance got into prone stance - That stance is not currently implemented.");
		Data.DurationMs = 0.0;
	}
}

bool UStanceModifierLogic::CanExpand(const UCharacterMoverComponent* MoverComp) const
{
	float StandingHalfHeight = 90.0f;
	float CurrentHalfHeight = 55.0f;

	USceneComponent* UpdatedComponent = MoverComp->GetUpdatedComponent();
	UPrimitiveComponent* UpdatedCompAsPrimitive = Cast<UPrimitiveComponent>(UpdatedComponent);

	if (const UCapsuleComponent* OriginalCapsule = UMovementUtils::GetOriginalComponentType<UCapsuleComponent>(MoverComp->GetOwner()))
	{
		StandingHalfHeight = OriginalCapsule->GetScaledCapsuleHalfHeight();
	}

	if (const UCapsuleComponent* CapsuleComponent = Cast<UCapsuleComponent>(UpdatedComponent))
	{
		CurrentHalfHeight = CapsuleComponent->GetScaledCapsuleHalfHeight();
	}

	const float HalfHeightDifference = StandingHalfHeight - CurrentHalfHeight;

	// TODO: pluggable shapes
	FCollisionQueryParams CapsuleParams(SCENE_QUERY_STAT(CrouchTrace), false, MoverComp->GetOwner());
	FCollisionResponseParams ResponseParam;
	UMovementUtils::InitCollisionParams(UpdatedCompAsPrimitive, CapsuleParams, ResponseParam);

	const FMoverDefaultSyncState* SyncState = MoverComp->GetSyncState().SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		UE_LOGF(LogMover, Warning, "UStanceModifierLogic::CanExpand found no FMoverDefaultSyncState, so the expanded pose cannot be tested. Treating the stance as unable to expand.");
		return false;
	}

	const FVector PawnLocation = SyncState->GetLocation_WorldSpace();
	const FQuat PawnRot = SyncState->GetOrientation_WorldSpace().Quaternion();
	float PawnRadius = 0.0f;
	float PawnHalfHeight = 0.0f;
	UpdatedCompAsPrimitive->CalcBoundingCylinder(PawnRadius, PawnHalfHeight);

	// TODO: Compensate for the difference between current capsule size and standing size
	const FCollisionShape StandingCapsuleShape = FCollisionShape::MakeCapsule(PawnRadius, StandingHalfHeight);
	const ECollisionChannel CollisionChannel = UpdatedCompAsPrimitive->GetCollisionObjectType();
	bool bEncroached = true;

	// TODO: We may need to expand this check to look at more than just the initial overlap - see CMC Uncrouch for details
	if (!ShouldExpandingMaintainBase(MoverComp))
	{
		// Expand in place
		bEncroached = UMovementUtils::OverlapTest(UpdatedComponent, UpdatedCompAsPrimitive, PawnLocation, PawnRot, CollisionChannel, StandingCapsuleShape, MoverComp->GetOwner());
	}
	else
	{
		// Expand while keeping base location the same.
		const FVector StandingLocation = PawnLocation + (HalfHeightDifference + 0.01f) * MoverComp->GetUpDirection();
		bEncroached = UMovementUtils::OverlapTest(UpdatedComponent, UpdatedCompAsPrimitive, StandingLocation, PawnRot, CollisionChannel, StandingCapsuleShape, MoverComp->GetOwner());
	}

	return !bEncroached;
}

bool UStanceModifierLogic::ShouldExpandingMaintainBase(const UCharacterMoverComponent* MoverComp) const
{
	return MoverComp->IsOnGround();
}

void UStanceModifierLogic::AdjustCapsule(UMoverComponent* MoverComp, float OldHalfHeight, float NewHalfHeight, float NewEyeHeight) const
{
	const float HalfHeightDifference = FMath::Abs(NewHalfHeight - OldHalfHeight);
	const bool bExpanding = OldHalfHeight < NewHalfHeight;

	// Eye height is absolute, so it's always safe to apply; only the relative offsets below must not be applied twice.
	if (APawn* MoverCompOwnerAsPawn = Cast<APawn>(MoverComp->GetOwner()))
	{
		MoverCompOwnerAsPawn->BaseEyeHeight = NewEyeHeight;
	}

	// Set capsule size to the new size. Already at it (e.g. an activation replayed), the offsets were applied before, so stop.
	if (UCapsuleComponent* CapsuleComponent = Cast<UCapsuleComponent>(MoverComp->GetOwner()->FindComponentByClass(UCapsuleComponent::StaticClass())))
	{
		if (CapsuleComponent->GetUnscaledCapsuleHalfHeight() == NewHalfHeight)
		{
			return;
		}

		CapsuleComponent->SetCapsuleSize(CapsuleComponent->GetUnscaledCapsuleRadius(), NewHalfHeight, false);
	}

	const FVector CapsuleOffset = MoverComp->GetUpDirection() * (bExpanding ? HalfHeightDifference : -HalfHeightDifference);
	// This is only used to add relative offset, so assuming z is up is fine here
	const FVector VisualOffset = FVector::UpVector * (bExpanding ? -HalfHeightDifference : HalfHeightDifference);

	// Adjust location of capsule, as setting its size left it floating
	TSharedPtr<FTeleportEffect> TeleportEffect = MakeShared<FTeleportEffect>();
	TeleportEffect->TargetLocation = MoverComp->GetUpdatedComponentTransform().GetLocation() + CapsuleOffset;
	MoverComp->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(TeleportEffect));

	// Add offset to visual component, as the base location has changed
	FTransform MoverVisualComponentOffset = MoverComp->GetBaseVisualComponentTransform();
	MoverVisualComponentOffset.SetLocation(MoverVisualComponentOffset.GetLocation() + VisualOffset);
	MoverComp->SetBaseVisualComponentTransform(MoverVisualComponentOffset);

	// A primary visual component is optional; without one there's nothing to move.
	if (USceneComponent* VisualComponent = MoverComp->GetPrimaryVisualComponent())
	{
		VisualComponent->SetRelativeLocation(MoverVisualComponentOffset.GetLocation(), false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void UStanceModifierLogic::ApplyMovementSettings(UMoverComponent* MoverComp, EStanceMode Stance) const
{
	switch (Stance)
	{
	default:
	case EStanceMode::Crouch:
		if (const UStanceSettings* StanceSettings = MoverComp->FindSharedSettings<UStanceSettings>())
		{
			if (UCommonLegacyMovementSettings* MovementSettings = MoverComp->FindSharedSettings_Mutable<UCommonLegacyMovementSettings>())
			{
				MovementSettings->Acceleration = StanceSettings->CrouchingMaxAcceleration;
				MovementSettings->MaxSpeed = StanceSettings->CrouchingMaxSpeed;
			}
		}
		break;

	// Prone isn't implemented, so there's nothing to apply
	case EStanceMode::Prone:
		UE_LOGF(LogMover, Warning, "Stance got into prone stance - That mode is not currently implemented fully.");
		break;
	}
}

void UStanceModifierLogic::RevertMovementSettings(UMoverComponent* MoverComp) const
{
	const UMoverComponent* CDOMoverComp = UMovementUtils::GetOriginalComponentType<UMoverComponent>(MoverComp->GetOwner());
	if (!CDOMoverComp)
	{
		return;
	}

	const UCommonLegacyMovementSettings* OriginalMovementSettings = CDOMoverComp->FindSharedSettings<UCommonLegacyMovementSettings>();
	UCommonLegacyMovementSettings* MovementSettings = MoverComp->FindSharedSettings_Mutable<UCommonLegacyMovementSettings>();
	if (MovementSettings && OriginalMovementSettings)
	{
		MovementSettings->Acceleration = OriginalMovementSettings->Acceleration;
		MovementSettings->MaxSpeed = OriginalMovementSettings->MaxSpeed;
	}
}
