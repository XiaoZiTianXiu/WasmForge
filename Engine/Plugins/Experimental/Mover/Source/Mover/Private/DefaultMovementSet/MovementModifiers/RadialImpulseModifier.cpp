// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/RadialImpulseModifier.h"
#include "Curves/CurveFloat.h"
#include "GameFramework/Actor.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RadialImpulseModifier)

FRadialImpulseModifierData::FRadialImpulseModifierData()
{
	// Lasts one substep, as the layered move does by default.
	DurationMs = 0.0;
	MoveSettings.MixMode = EMoveMixMode::AdditiveVelocity;
}

bool FRadialImpulseModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FRadialImpulseModifierData& OtherData = static_cast<const FRadialImpulseModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& Location == OtherData.Location
		&& LocationActor == OtherData.LocationActor
		&& Radius == OtherData.Radius
		&& Magnitude == OtherData.Magnitude
		&& bIsPush == OtherData.bIsPush
		&& bNoVerticalVelocity == OtherData.bNoVerticalVelocity
		&& DistanceFalloff == OtherData.DistanceFalloff
		&& MagnitudeOverTime == OtherData.MagnitudeOverTime
		&& bUseFixedWorldDirection == OtherData.bUseFixedWorldDirection
		&& (!bUseFixedWorldDirection || FixedWorldDirection == OtherData.FixedWorldDirection);
}

void FRadialImpulseModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	Ar << Location;
	Ar << LocationActor;
	Ar << Radius;
	Ar << Magnitude;
	Ar << bIsPush;
	Ar << bNoVerticalVelocity;
	Ar << DistanceFalloff;
	Ar << MagnitudeOverTime;
	Ar << bUseFixedWorldDirection;

	// Not replicated unless used, so equality only compares it when it's used.
	if (bUseFixedWorldDirection)
	{
		Ar << FixedWorldDirection;
	}
}

void FRadialImpulseModifierData::AddReferencedObjects(FReferenceCollector& Collector) const
{
	// The collector may clear the references, which this const override can't otherwise allow.
	Collector.AddReferencedObject(const_cast<TObjectPtr<AActor>&>(LocationActor));
	Collector.AddReferencedObject(const_cast<TObjectPtr<UCurveFloat>&>(DistanceFalloff));
	Collector.AddReferencedObject(const_cast<TObjectPtr<UCurveFloat>&>(MagnitudeOverTime));
}

URadialImpulseModifierLogic::URadialImpulseModifierLogic()
{
	SetInstancedDataType(FRadialImpulseModifierData::StaticStruct());
}

bool URadialImpulseModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FRadialImpulseModifierData& Data = AccessExecutionData<FRadialImpulseModifierData>();

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	const FVector ActorLocation = SyncState->GetLocation_WorldSpace();
	const FVector ImpulseLocation = Data.LocationActor ? Data.LocationActor->GetActorLocation() : Data.Location;
	const float Distance = FVector::Dist(ImpulseLocation, ActorLocation);
	if (Distance >= Data.Radius)
	{
		return false;
	}

	float MagnitudeFactor = 1.0f;
	if (Data.DistanceFalloff)
	{
		const float DistanceFactor = Data.DistanceFalloff->GetFloatValue(FMath::Clamp(Distance / Data.Radius, 0.0f, 1.0f));
		MagnitudeFactor -= 1.0f - DistanceFactor;
	}

	if (Data.MagnitudeOverTime && Data.DurationMs > 0.0)
	{
		const double ElapsedFraction = FMath::Clamp((Params.TimeStep.BaseSimTimeMs - Data.StartSimTimeMs) / Data.DurationMs, 0.0, 1.0);
		MagnitudeFactor -= 1.0f - Data.MagnitudeOverTime->GetFloatValue(ElapsedFraction);
	}

	const float CurrentMagnitude = Data.Magnitude * FMath::Clamp(MagnitudeFactor, 0.0f, 1.0f);

	FVector Velocity;
	if (Data.bUseFixedWorldDirection)
	{
		Velocity = Data.FixedWorldDirection.Vector() * CurrentMagnitude;
	}
	else
	{
		Velocity = (ImpulseLocation - ActorLocation).GetSafeNormal() * CurrentMagnitude;
		if (Data.bIsPush)
		{
			Velocity *= -1.0f;
		}
	}

	if (Data.bNoVerticalVelocity)
	{
		// Keeps the magnitude, as the layered move does.
		const FPlane MovementPlane(FVector::ZeroVector, UE::Mover::MoveProposerUtils::GetUpDirection(Params.SimContext));
		Velocity = UMovementUtils::ConstrainToPlane(Velocity, MovementPlane);
	}

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;
	OutProposedMove.LinearVelocity = Velocity;
	return true;
}

void URadialImpulseModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FRadialImpulseModifierData>().MoveSettings);
}

uint8 URadialImpulseModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FRadialImpulseModifierData>().MoveSettings.Priority;
}
