// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/LaunchModifier.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LaunchModifier)

FLaunchModifierData::FLaunchModifierData()
{
	DurationMs = 0.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;
}

bool FLaunchModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FLaunchModifierData& OtherData = static_cast<const FLaunchModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& LaunchVelocity == OtherData.LaunchVelocity
		&& ForceMovementMode == OtherData.ForceMovementMode;
}

void FLaunchModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	// Full precision: equality is exact, so a quantized copy would always differ from the predicted one and force corrections.
	Ar << LaunchVelocity;

	bool bHasForcedMovementMode = !ForceMovementMode.IsNone();
	Ar.SerializeBits(&bHasForcedMovementMode, 1);
	if (bHasForcedMovementMode)
	{
		Ar << ForceMovementMode;
	}
	else
	{
		ForceMovementMode = NAME_None;
	}
}

ULaunchModifierLogic::ULaunchModifierLogic()
{
	SetInstancedDataType(FLaunchModifierData::StaticStruct());
}

bool ULaunchModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FLaunchModifierData& Data = AccessExecutionData<FLaunchModifierData>();
	OutProposedMove.MixMode = Data.MoveSettings.MixMode;
	OutProposedMove.LinearVelocity = Data.LaunchVelocity;
	OutProposedMove.PreferredMode = Data.ForceMovementMode;
	return true;
}

void ULaunchModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FLaunchModifierData>().MoveSettings);
}

uint8 ULaunchModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FLaunchModifierData>().MoveSettings.Priority;
}
