// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/JumpToModifier.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveVector.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(JumpToModifier)

FJumpToModifierData::FJumpToModifierData()
{
	DurationMs = 1000.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;
}

bool FJumpToModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FJumpToModifierData& OtherData = static_cast<const FJumpToModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& JumpDistance == OtherData.JumpDistance
		&& JumpHeight == OtherData.JumpHeight
		&& bUseActorRotation == OtherData.bUseActorRotation
		&& (bUseActorRotation || JumpRotation == OtherData.JumpRotation)
		&& PathOffsetCurve == OtherData.PathOffsetCurve
		&& TimeMappingCurve == OtherData.TimeMappingCurve;
}

void FJumpToModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	Ar << JumpDistance;
	Ar << JumpHeight;
	Ar << bUseActorRotation;

	// Not replicated unless used, so equality only compares it when it's used.
	if (!bUseActorRotation)
	{
		Ar << JumpRotation;
	}

	Ar << PathOffsetCurve;
	Ar << TimeMappingCurve;
}

void FJumpToModifierData::AddReferencedObjects(FReferenceCollector& Collector) const
{
	// The collector may clear the references, which this const override can't otherwise allow.
	Collector.AddReferencedObject(const_cast<TObjectPtr<UCurveVector>&>(PathOffsetCurve));
	Collector.AddReferencedObject(const_cast<TObjectPtr<UCurveFloat>&>(TimeMappingCurve));
}

UJumpToModifierLogic::UJumpToModifierLogic()
{
	SetInstancedDataType(FJumpToModifierData::StaticStruct());
}

FVector UJumpToModifierLogic::GetRelativeLocation(const FJumpToModifierData& Data, float MoveFraction, const FRotator& Rotation)
{
	FVector PathOffset = FVector::ZeroVector;
	if (Data.PathOffsetCurve)
	{
		PathOffset = UE::Mover::MoveProposerUtils::EvaluateCurveAtFraction(*Data.PathOffsetCurve, MoveFraction);
	}
	else
	{
		// The default jump parabola maps the move fraction in [0, 1] to a height fraction in [0, 1]: -(2x - 1)^2 + 1.
		const float Phi = 2.0f * MoveFraction - 1.0f;
		PathOffset.Z = 1.0f - Phi * Phi;
	}

	if (Data.JumpHeight >= 0.0f)
	{
		PathOffset.Z *= Data.JumpHeight;
	}

	// Pitch is left out of the jump's facing space.
	FRotator FacingRotation = Rotation;
	FacingRotation.Pitch = 0.0f;
	return FacingRotation.RotateVector(FVector(MoveFraction * Data.JumpDistance, 0.0f, 0.0f) + PathOffset);
}

bool UJumpToModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FJumpToModifierData& Data = AccessExecutionData<FJumpToModifierData>();
	const FMoverTimeStep& TimeStep = Params.TimeStep;
	const float DeltaSeconds = TimeStep.StepMs * 0.001f;
	if (Data.DurationMs <= 0.0 || DeltaSeconds <= UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	float CurrentTimeFraction = static_cast<float>((TimeStep.BaseSimTimeMs - Data.StartSimTimeMs) / Data.DurationMs);
	float TargetTimeFraction = CurrentTimeFraction + static_cast<float>(TimeStep.StepMs / Data.DurationMs);

	// Past the end, both are pulled back so the jump keeps its final velocity.
	if (TargetTimeFraction > 1.0f)
	{
		const float Overshoot = TargetTimeFraction - 1.0f;
		TargetTimeFraction -= Overshoot;
		CurrentTimeFraction -= Overshoot;
	}

	float CurrentMoveFraction = CurrentTimeFraction;
	float TargetMoveFraction = TargetTimeFraction;
	if (Data.TimeMappingCurve)
	{
		CurrentMoveFraction = UE::Mover::MoveProposerUtils::EvaluateCurveAtFraction(*Data.TimeMappingCurve, CurrentMoveFraction);
		TargetMoveFraction = UE::Mover::MoveProposerUtils::EvaluateCurveAtFraction(*Data.TimeMappingCurve, TargetMoveFraction);
	}

	const FRotator Rotation = Data.bUseActorRotation ? SyncState->GetOrientation_WorldSpace() : Data.JumpRotation;
	const FVector CurrentRelativeLocation = GetRelativeLocation(Data, CurrentMoveFraction, Rotation);
	const FVector TargetRelativeLocation = GetRelativeLocation(Data, TargetMoveFraction, Rotation);

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;
	OutProposedMove.LinearVelocity = (TargetRelativeLocation - CurrentRelativeLocation) / DeltaSeconds;

	if (const UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner))
	{
		if (const UCommonLegacyMovementSettings* CommonLegacySettings = MoverComp->FindSharedSettings<UCommonLegacyMovementSettings>())
		{
			OutProposedMove.PreferredMode = CommonLegacySettings->AirMovementModeName;
		}
	}

	return true;
}

void UJumpToModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FJumpToModifierData>().MoveSettings);
}

uint8 UJumpToModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FJumpToModifierData>().MoveSettings.Priority;
}
