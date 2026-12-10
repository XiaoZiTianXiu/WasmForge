// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoveLibrary/MovementMixer.h"

/**
 * Blends the root motion from the character's UAF graphs into the Mover step move. On the first substep it runs
 * each bound graph once through UE::UAF::Mover::RunGraphStepOnce and converts the root motion to a velocity.
 * On later substeps it blends that velocity into the move by the weight the graph set.
 */
class MOVERANIMNEXT_API FUAFMoverMixer : public FMovementMixer
{
public:
	int32 PredictionSteps = 15;
	float PredictionSecondsPerStep = 0.1f;

	virtual void FinalizeMoveMix(const FMoverFinalMixContext& Context, FProposedMove& InOutMove) override;

private:
	// The contribution from the first substep.
	int32 CachedFrame = INDEX_NONE;
	double LastBaseSimTimeMs = TNumericLimits<double>::Max();
	bool bHasContribution = false;
	bool bFinalMoveWritten = false;
	bool bKeepBaseVerticalVelocity = false;
	bool bApplyRootMotionRotation = true;
	float BlendWeight = 0.0f;
	FVector LinearVelocity = FVector::ZeroVector;
	FVector AngularVelocityDegrees = FVector::ZeroVector;
};
