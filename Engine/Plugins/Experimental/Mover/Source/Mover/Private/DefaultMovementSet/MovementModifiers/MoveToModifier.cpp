// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/MoveToModifier.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveVector.h"
#include "GameFramework/Actor.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoveToModifier)

FMoveToModifierData::FMoveToModifierData()
{
	DurationMs = 1000.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;
}

bool FMoveToModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type or one derived from it.
	const FMoveToModifierData& OtherData = static_cast<const FMoveToModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& StartLocation == OtherData.StartLocation
		&& TargetLocation == OtherData.TargetLocation
		&& bRestrictSpeedToExpected == OtherData.bRestrictSpeedToExpected
		&& PathOffsetCurve == OtherData.PathOffsetCurve
		&& TimeMappingCurve == OtherData.TimeMappingCurve;
}

void FMoveToModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	Ar << StartLocation;
	Ar << TargetLocation;
	Ar << bRestrictSpeedToExpected;
	Ar << PathOffsetCurve;
	Ar << TimeMappingCurve;
}

void FMoveToModifierData::AddReferencedObjects(FReferenceCollector& Collector) const
{
	// The collector may clear the references, which this const override can't otherwise allow.
	Collector.AddReferencedObject(const_cast<TObjectPtr<UCurveVector>&>(PathOffsetCurve));
	Collector.AddReferencedObject(const_cast<TObjectPtr<UCurveFloat>&>(TimeMappingCurve));
}

UMoveToModifierLogic::UMoveToModifierLogic()
{
	SetInstancedDataType(FMoveToModifierData::StaticStruct());
}

FVector UMoveToModifierLogic::GetPathLocation(const FMoveToModifierData& Data, float MoveFraction)
{
	FVector PathLocation = FMath::Lerp(Data.StartLocation, Data.TargetLocation, MoveFraction);

	if (Data.PathOffsetCurve)
	{
		// Pitch is left out of the offset's facing space.
		FRotator FacingRotation = (Data.TargetLocation - Data.StartLocation).Rotation();
		FacingRotation.Pitch = 0.0f;
		PathLocation += FacingRotation.RotateVector(UE::Mover::MoveProposerUtils::EvaluateCurveAtFraction(*Data.PathOffsetCurve, MoveFraction));
	}

	return PathLocation;
}

float UMoveToModifierLogic::GetMoveFraction(const FMoveToModifierData& Data, double SimTimeMs)
{
	const float TimeFraction = static_cast<float>((SimTimeMs - Data.StartSimTimeMs) / Data.DurationMs);
	return Data.TimeMappingCurve ? UE::Mover::MoveProposerUtils::EvaluateCurveAtFraction(*Data.TimeMappingCurve, TimeFraction) : TimeFraction;
}

bool UMoveToModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FMoveToModifierData& Data = AccessExecutionData<FMoveToModifierData>();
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

	const FVector PathLocation = GetPathLocation(Data, GetMoveFraction(Data, TimeStep.BaseSimTimeMs));
	FVector Velocity = (PathLocation - SyncState->GetLocation_WorldSpace()) / DeltaSeconds;

	if (Data.bRestrictSpeedToExpected && !Velocity.IsNearlyZero(UE_KINDA_SMALL_NUMBER))
	{
		// The speed the path itself needs: from where an unobstructed actor would have been at the previous substep's start.
		const FVector PreviousPathLocation = GetPathLocation(Data, GetMoveFraction(Data, TimeStep.BaseSimTimeMs - TimeStep.StepMs));
		const float ExpectedSpeed = ((PathLocation - PreviousPathLocation) / DeltaSeconds).Size();

		// Some small error is allowed, in cm/s.
		constexpr float ErrorAllowance = 0.5f;
		if (Velocity.SizeSquared() > FMath::Square(ExpectedSpeed + ErrorAllowance))
		{
			Velocity = Velocity.GetSafeNormal() * ExpectedSpeed;
		}
	}

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;
	OutProposedMove.LinearVelocity = Velocity;
	return true;
}

bool FMoveToDynamicModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	// The base comparison checks the script struct, so Other is of this type when it passes.
	return FMoveToModifierData::operator==(Other)
		&& LocationActor == static_cast<const FMoveToDynamicModifierData&>(Other).LocationActor;
}

void FMoveToDynamicModifierData::NetSerialize(FArchive& Ar)
{
	FMoveToModifierData::NetSerialize(Ar);
	Ar << LocationActor;
}

void FMoveToDynamicModifierData::AddReferencedObjects(FReferenceCollector& Collector) const
{
	FMoveToModifierData::AddReferencedObjects(Collector);
	Collector.AddReferencedObject(const_cast<TObjectPtr<AActor>&>(LocationActor));
}

UMoveToDynamicModifierLogic::UMoveToDynamicModifierLogic()
{
	SetInstancedDataType(FMoveToDynamicModifierData::StaticStruct());
}

bool UMoveToDynamicModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FMoveToDynamicModifierData& Data = AccessExecutionData<FMoveToDynamicModifierData>();
	if (Data.LocationActor)
	{
		Data.TargetLocation = Data.LocationActor->GetActorLocation();
	}

	return Super::GenerateMove(Params, OutProposedMove);
}

void UMoveToModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FMoveToModifierData>().MoveSettings);
}

uint8 UMoveToModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FMoveToModifierData>().MoveSettings.Priority;
}
