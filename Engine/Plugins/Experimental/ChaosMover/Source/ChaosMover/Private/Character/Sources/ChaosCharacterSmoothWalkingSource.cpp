// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Sources/ChaosCharacterSmoothWalkingSource.h"

#include "Character/Modes/ChaosSmoothWalkingState.h"
#include "Math/SpringMath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterSmoothWalkingSource)

TConstArrayView<const UScriptStruct*> UChaosCharacterSmoothWalkingSource::GetPersistentSyncStateTypes() const
{
	static const UScriptStruct* Types[] = { FChaosSmoothWalkingState::StaticStruct() };
	return Types;
}

float UChaosCharacterSmoothWalkingSource::GetAcceleration() const
{
	return AccelerationOverride.IsSet() ? AccelerationOverride.GetValue() : Acceleration;
}

// ---------------------------------------------------------------------------
// ApplyWalkMove: spring-damper smoothing
// ---------------------------------------------------------------------------

void UChaosCharacterSmoothWalkingSource::ApplyWalkMove(
	FMoverTickStartData& StartState,
	float DeltaSeconds,
	const FVector& DesiredVelocity,
	const FQuat& DesiredFacing,
	const FQuat& CurrentFacing,
	FVector& InOutAngularVelocityDegrees,
	FVector& InOutVelocity)
{
	// PersistentState was pre-populated from StartState by UChaosCompositeMovementMode
	// before GenerateMove_Async was called, so we read/write it directly.
	bool bStateAdded = false;
	FChaosSmoothWalkingState& SpringState = PersistentState.FindOrAddMutableDataByType<FChaosSmoothWalkingState>(bStateAdded);

	if (bStateAdded)
	{
		SpringState.SpringVelocity              = InOutVelocity;
		SpringState.SpringAcceleration          = FVector::ZeroVector;
		SpringState.IntermediateVelocity        = InOutVelocity;
		SpringState.IntermediateFacing          = CurrentFacing;
		SpringState.IntermediateAngularVelocity = FVector::ZeroVector;
	}

	// How much did our internal spring velocity match the actual velocity last frame?
	const float VelocityMatch = FMath::Clamp(
		SpringState.SpringVelocity.Dot(InOutVelocity) /
		FMath::Max(InOutVelocity.Length() * SpringState.SpringVelocity.Length(), UE_SMALL_NUMBER),
		0.0f, 1.0f);

	// If outside influences (collisions, pushes) changed our velocity, smoothly reset
	// the intermediate velocity towards the actual velocity.
	FMath::ExponentialSmoothingApprox(
		SpringState.IntermediateVelocity,
		InOutVelocity,
		DeltaSeconds,
		(OutsideInfluenceSmoothingTime + UE_KINDA_SMALL_NUMBER) / FMath::Max(1.0f - VelocityMatch, UE_KINDA_SMALL_NUMBER));

	// Update spring velocity to match real velocity before applying the spring.
	SpringState.SpringVelocity = InOutVelocity;

	// Rotate intermediate velocity towards desired direction.
	if (TurningStrength > 0.0f && !DesiredVelocity.IsNearlyZero())
	{
		FMath::ExponentialSmoothingApprox(
			SpringState.IntermediateVelocity,
			DesiredVelocity.GetSafeNormal() * SpringState.IntermediateVelocity.Length(),
			DeltaSeconds,
			SpringMath::StrengthToSmoothingTime(TurningStrength));
	}

	// Determine whether we are accelerating or decelerating.
	const bool bIsAccelerating = (1.01f * DesiredVelocity.SquaredLength()) > SpringState.SpringVelocity.SquaredLength();
	const float CurrentAcceleration       = GetAcceleration();
	const float LateralAccelerationMag    = bIsAccelerating ? (1.0f - DirectionalAccelerationFactor) * CurrentAcceleration : Deceleration;
	const float DirectionalAccelerationMag = bIsAccelerating ? DirectionalAccelerationFactor * CurrentAcceleration : 0.0f;

	const float PreviousVelocityLength = SpringState.IntermediateVelocity.Length();
	const FVector VelocityDifference   = DesiredVelocity - SpringState.IntermediateVelocity;

	const FVector LateralAccelerationVector =
		VelocityDifference.GetSafeNormal() *
		FMath::Min(LateralAccelerationMag, VelocityDifference.Length() / FMath::Max(DeltaSeconds, UE_SMALL_NUMBER));

	const FVector DirectionalAccelerationVector = DesiredVelocity.GetSafeNormal() * DirectionalAccelerationMag;
	const FVector DesiredAcceleration = LateralAccelerationVector + DirectionalAccelerationVector;

	// Integrate desired acceleration to estimate the next intermediate target (avoids overshoot).
	FVector NextVelocity = (VelocityDifference.Dot(DesiredAcceleration * DeltaSeconds) < VelocityDifference.SquaredLength())
		? (SpringState.IntermediateVelocity + DesiredAcceleration * DeltaSeconds)
		: DesiredVelocity;

	NextVelocity = NextVelocity.GetClampedToMaxSize(FMath::Max(PreviousVelocityLength, DesiredVelocity.Length()));

	const float VelocitySmoothingTime         = bIsAccelerating ? AccelerationSmoothingTime : DecelerationSmoothingTime;
	const float VelocitySmoothingCompensation = bIsAccelerating ? AccelerationSmoothingCompensation : DecelerationSmoothingCompensation;
	const float LagSeconds = DeltaSeconds + (VelocitySmoothingCompensation * VelocitySmoothingTime);

	FVector TrackVelocity = (VelocityDifference.Dot(DesiredAcceleration * LagSeconds) < VelocityDifference.SquaredLength())
		? (SpringState.IntermediateVelocity + DesiredAcceleration * LagSeconds)
		: DesiredVelocity;

	TrackVelocity = TrackVelocity.GetClampedToMaxSize(FMath::Max(PreviousVelocityLength, DesiredVelocity.Length()));

	SpringMath::CriticalSpringDamper(SpringState.SpringVelocity, SpringState.SpringAcceleration, TrackVelocity, VelocitySmoothingTime, DeltaSeconds);

	// Velocity deadzone snap.
	if ((DesiredVelocity - SpringState.SpringVelocity).SquaredLength() < FMath::Square(VelocityDeadzoneThreshold))
	{
		SpringState.SpringVelocity = DesiredVelocity;

		if (SpringState.SpringAcceleration.SquaredLength() < FMath::Square(AccelerationDeadzoneThreshold))
		{
			SpringState.SpringAcceleration = FVector::ZeroVector;
		}
	}

	InOutVelocity                    = SpringState.SpringVelocity;
	SpringState.IntermediateVelocity = NextVelocity;

	FVector CurrentAngularVelocityRadians = FMath::DegreesToRadians(InOutAngularVelocityDegrees);
	FQuat UpdatedFacing = CurrentFacing;

	// Facing smoothing: single or double spring.
	if (bSmoothFacingWithDoubleSpring)
	{
		SpringMath::CriticalSpringDamperQuat(SpringState.IntermediateFacing, SpringState.IntermediateAngularVelocity, DesiredFacing, FacingSmoothingTime / 2.0f, DeltaSeconds);
		SpringMath::CriticalSpringDamperQuat(UpdatedFacing, CurrentAngularVelocityRadians, SpringState.IntermediateFacing, FacingSmoothingTime / 2.0f, DeltaSeconds);
	}
	else
	{
		SpringState.IntermediateFacing          = DesiredFacing;
		SpringState.IntermediateAngularVelocity = CurrentAngularVelocityRadians;
		SpringMath::CriticalSpringDamperQuat(UpdatedFacing, CurrentAngularVelocityRadians, DesiredFacing, FacingSmoothingTime, DeltaSeconds);
	}

	// Facing deadzone snap.
	if (DesiredFacing.AngularDistance(UpdatedFacing) < FMath::DegreesToRadians(FacingDeadzoneThreshold))
	{
		CurrentAngularVelocityRadians = DeltaSeconds > 0.0f
			? ((CurrentFacing.Inverse() * UpdatedFacing).GetShortestArcWith(FQuat::Identity)).ToRotationVector() / DeltaSeconds
			: FVector::ZeroVector;

		SpringState.IntermediateFacing = DesiredFacing;

		if (CurrentAngularVelocityRadians.SquaredLength() < FMath::Square(FMath::DegreesToRadians(AngularVelocityDeadzoneThreshold)))
		{
			SpringState.IntermediateAngularVelocity = FVector::ZeroVector;
		}
	}

	InOutAngularVelocityDegrees = FMath::RadiansToDegrees(CurrentAngularVelocityRadians);
}
