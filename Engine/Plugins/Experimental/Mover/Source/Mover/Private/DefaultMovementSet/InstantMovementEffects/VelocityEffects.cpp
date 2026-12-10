// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/InstantMovementEffects/VelocityEffects.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VelocityEffects)

bool FMovementModifierFinishVelocitySettings::operator==(const FMovementModifierFinishVelocitySettings& Other) const
{
	// Only the value the mode uses counts, since only it is replicated.
	if (FinishVelocityMode != Other.FinishVelocityMode)
	{
		return false;
	}

	switch (FinishVelocityMode)
	{
	case EMovementModifierFinishVelocityMode::SetVelocity:
		return SetVelocity == Other.SetVelocity;
	case EMovementModifierFinishVelocityMode::ClampVelocity:
		return ClampVelocity == Other.ClampVelocity;
	default:
		return true;
	}
}

void FMovementModifierFinishVelocitySettings::NetSerialize(FArchive& Ar)
{
	// Full precision: modifier data compares exactly, so a quantized copy would always look mispredicted.
	Ar << FinishVelocityMode;
	if (FinishVelocityMode == EMovementModifierFinishVelocityMode::SetVelocity)
	{
		Ar << SetVelocity;
	}
	else if (FinishVelocityMode == EMovementModifierFinishVelocityMode::ClampVelocity)
	{
		Ar << ClampVelocity;
	}
}

namespace UE::Mover::Private
{
	static bool ApplyFinishVelocity(const FMovementModifierFinishVelocitySettings& Settings, FMoverSyncState& OutputState)
	{
		FMoverDefaultSyncState* SyncState = OutputState.SyncStateCollection.FindMutableDataByType<FMoverDefaultSyncState>();
		if (!SyncState)
		{
			return false;
		}

		const FVector CurrentVelocity = SyncState->GetVelocity_WorldSpace();
		FVector NewVelocity = CurrentVelocity;
		switch (Settings.FinishVelocityMode)
		{
		case EMovementModifierFinishVelocityMode::SetVelocity:
			NewVelocity = Settings.SetVelocity;
			break;
		case EMovementModifierFinishVelocityMode::ClampVelocity:
			NewVelocity = CurrentVelocity.GetClampedToMaxSize(FMath::Max(Settings.ClampVelocity, 0.0f));
			break;
		default:
			break;
		}

		if (NewVelocity == CurrentVelocity)
		{
			return false;
		}

		// Setting the transforms re-captures the movement base, but leaves the intent relative to it, so a base that rotated since the
		// last capture would turn the intent. Keep its world direction instead.
		const FVector WorldIntent = SyncState->GetIntent_WorldSpace();
		SyncState->SetTransforms_WorldSpace(SyncState->GetLocation_WorldSpace(), SyncState->GetOrientation_WorldSpace(), NewVelocity,
			SyncState->GetAngularVelocityDegrees_WorldSpace(), SyncState->GetMovementBase(), SyncState->GetMovementBaseBoneName());
		SyncState->MoveDirectionIntent = SyncState->GetMovementBase()
			? SyncState->GetCapturedMovementBaseQuat().UnrotateVector(WorldIntent)
			: WorldIntent;
		return true;
	}
}

bool FMovementModifierFinishVelocityEffect::ApplyMovementEffect(FApplyInstantMovementEffectParams& ApplyEffectParams)
{
	return UE::Mover::Private::ApplyFinishVelocity(Settings, ApplyEffectParams.OutputState);
}

bool FMovementModifierFinishVelocityEffect::ApplyMovementEffect_Async(FApplyMovementEffectParams_Async& ApplyEffectParams, FMoverSyncState& OutputState)
{
	return UE::Mover::Private::ApplyFinishVelocity(Settings, OutputState);
}

void FMovementModifierFinishVelocityEffect::NetSerialize(FArchive& Ar)
{
	Super::NetSerialize(Ar);
	Settings.NetSerialize(Ar);
}

FString FMovementModifierFinishVelocityEffect::ToSimpleString() const
{
	return TEXT("MovementModifierFinishVelocity");
}
