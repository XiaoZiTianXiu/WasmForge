// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveVector.h"
#include "MovementModifierLogic.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoveProposerSettings)

bool FMoveProposerSettings::operator==(const FMoveProposerSettings& Other) const
{
	return MixMode == Other.MixMode
		&& Priority == Other.Priority
		&& FinishVelocitySettings == Other.FinishVelocitySettings;
}

void FMoveProposerSettings::NetSerialize(FArchive& Ar)
{
	Ar << MixMode;
	Ar << Priority;
	FinishVelocitySettings.NetSerialize(Ar);
}

namespace UE::Mover::MoveProposerUtils
{
	void QueueFinishVelocityEffect(const FInstancedMovementModifierDeactivatedParams& Params, const FMoveProposerSettings& Settings)
	{
		// For a modifier absent from applied state, the finish velocity was applied in the tick where it really ended, so that state has it.
		if (Params.Reason == EMovementModifierDeactivationReason::StateApplied
			|| Settings.FinishVelocitySettings.FinishVelocityMode == EMovementModifierFinishVelocityMode::MaintainVelocity
			|| !Params.SimContext.Simulation)
		{
			return;
		}

		TSharedPtr<FMovementModifierFinishVelocityEffect> Effect = MakeShared<FMovementModifierFinishVelocityEffect>();
		Effect->Settings = Settings.FinishVelocitySettings;

		// Applied in this substep: effects queued during the tick are applied before the movement mode generates its move.
		Params.SimContext.Simulation->QueueInstantMovementEffect_Internal(Params.TimeStep, Effect);
	}

	FVector GetUpDirection(const FMoverSimContext& SimContext)
	{
		return SimContext.Simulation ? SimContext.Simulation->GetUpDirection() : FVector::UpVector;
	}

	float EvaluateCurveAtFraction(const UCurveFloat& Curve, float Fraction)
	{
		float MinTime = 0.0f;
		float MaxTime = 1.0f;
		Curve.GetTimeRange(MinTime, MaxTime);
		return Curve.GetFloatValue(FMath::GetRangeValue(FVector2f(MinTime, MaxTime), Fraction));
	}

	FVector EvaluateCurveAtFraction(const UCurveVector& Curve, float Fraction)
	{
		float MinTime = 0.0f;
		float MaxTime = 1.0f;
		Curve.GetTimeRange(MinTime, MaxTime);
		return Curve.GetVectorValue(FMath::GetRangeValue(FVector2f(MinTime, MaxTime), Fraction));
	}
}
