// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/TransformTrajectoryModifier.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TransformTrajectoryModifier)

FTransformTrajectoryModifierData::FTransformTrajectoryModifierData()
{
	DurationMs = -1.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideAll;
}

bool FTransformTrajectoryModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FTransformTrajectoryModifierData& OtherData = static_cast<const FTransformTrajectoryModifierData&>(Other);
	if (MoveSettings != OtherData.MoveSettings || bCorrectDrift != OtherData.bCorrectDrift || Trajectory.Samples.Num() != OtherData.Trajectory.Samples.Num())
	{
		return false;
	}

	for (int32 SampleIndex = 0; SampleIndex < Trajectory.Samples.Num(); ++SampleIndex)
	{
		const FTransformTrajectorySample& Sample = Trajectory.Samples[SampleIndex];
		const FTransformTrajectorySample& OtherSample = OtherData.Trajectory.Samples[SampleIndex];
		if (Sample.Facing != OtherSample.Facing || Sample.Position != OtherSample.Position || Sample.TimeInSeconds != OtherSample.TimeInSeconds)
		{
			return false;
		}
	}

	return true;
}

void FTransformTrajectoryModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	Ar << Trajectory;
	Ar << bCorrectDrift;
}

UTransformTrajectoryModifierLogic::UTransformTrajectoryModifierLogic()
{
	SetInstancedDataType(FTransformTrajectoryModifierData::StaticStruct());
}

void UTransformTrajectoryModifierLogic::OnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	FTransformTrajectoryModifierData& Data = AccessExecutionData<FTransformTrajectoryModifierData>();

	// FTransformTrajectorySample::Lerp asserts that facings are normalized, and these may come from Blueprint or an asset. Facings that
	// pass are left alone: renormalizing can change their last bits, and a replicated activation must compare equal to the authority's.
	for (FTransformTrajectorySample& Sample : Data.Trajectory.Samples)
	{
		if (!Sample.Facing.IsNormalized())
		{
			Sample.Facing.Normalize();
		}
	}

	if (Data.DurationMs < 0.0 && !Data.Trajectory.Samples.IsEmpty())
	{
		Data.DurationMs = FMath::Max(Data.Trajectory.Samples.Last().TimeInSeconds, 0.0f) * 1000.0;
	}
}

bool UTransformTrajectoryModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FTransformTrajectoryModifierData& Data = AccessExecutionData<FTransformTrajectoryModifierData>();
	if (Data.Trajectory.Samples.Num() < 2)
	{
		Data.DurationMs = 0.0;
		return false;
	}

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;
	if (DeltaSeconds <= UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const float ElapsedSeconds = static_cast<float>((Params.TimeStep.BaseSimTimeMs - Data.StartSimTimeMs) * 0.001);

	// The activation ends at a substep boundary, so a duration shorter than the trajectory would otherwise let the last substep sample
	// past it.
	float StepEndSeconds = ElapsedSeconds + DeltaSeconds;
	if (Data.DurationMs >= 0.0)
	{
		StepEndSeconds = FMath::Min(StepEndSeconds, static_cast<float>(Data.DurationMs * 0.001));
	}

	const FTransform TrajectoryStepStart = Data.Trajectory.GetSampleAtTime(ElapsedSeconds, /*bExtrapolate*/ false).GetTransform();
	const FTransform TrajectoryStepEnd = Data.Trajectory.GetSampleAtTime(StepEndSeconds, /*bExtrapolate*/ false).GetTransform();

	FTransform StepFrom = TrajectoryStepStart;
	if (Data.bCorrectDrift)
	{
		// Measured from where the simulation has the actor, which may be ahead of the actor itself, so displacement it failed to
		// achieve is made up over the following substeps.
		const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		if (!SyncState)
		{
			return false;
		}

		StepFrom = FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());
	}

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;
	OutProposedMove.LinearVelocity = (TrajectoryStepEnd.GetTranslation() - StepFrom.GetTranslation()) / DeltaSeconds;

	// Mover applies angular velocity in the actor's frame (see UMovementUtils::ApplyAngularVelocityToQuat), so the delta is taken in
	// that frame. The layered move takes it in world space, which only matches while the actor is upright.
	FQuat LocalRotationDelta = StepFrom.GetRotation().Inverse() * TrajectoryStepEnd.GetRotation();
	LocalRotationDelta.EnforceShortestArcWith(FQuat::Identity);
	OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(LocalRotationDelta.ToRotationVector() / DeltaSeconds);
	return true;
}

void UTransformTrajectoryModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FTransformTrajectoryModifierData>().MoveSettings);
}

uint8 UTransformTrajectoryModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FTransformTrajectoryModifierData>().MoveSettings.Priority;
}
