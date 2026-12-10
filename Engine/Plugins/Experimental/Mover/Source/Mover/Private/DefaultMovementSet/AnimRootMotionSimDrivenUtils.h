// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UMoverBlackboard;
struct FAnimRootMotionSimDrivenProgress;
struct FMoverAnimMontageState;
struct FMoverSimDrivenMontageEntry;
struct FMoverTimeStep;

/**
 * Montage root motion computed entirely in the simulation, without game-thread objects, so it can run off the game thread. Shared by
 * FLayeredMove_AnimRootMotion_SimDriven and UAnimRootMotionSimDrivenModifierLogic.
 */
namespace UE::Mover::AnimRootMotionSimDriven
{
	/**
	 * Extracts the montage's root motion between two positions, skew-warped toward the motion warping targets on the blackboard, and
	 * converts it to a world-space delta for an actor at SimActorTransform. The mesh's transform relative to the actor also comes from
	 * the blackboard; both are written there each substep by the simulation (see AnimRootMotionBlackboard).
	 * @param OutLocalRootMotion The warped root motion in mesh-component space.
	 */
	FTransform ExtractWorldRootMotion(const FMoverAnimMontageState& MontageState, float ExtractionStartPosition, float ExtractionEndPosition,
		const FTransform& SimActorTransform, const UMoverBlackboard* SimBlackboard, FTransform& OutLocalRootMotion);

	/**
	 * Clamps ExtractionEndPosition to the montage and advances InOutProgress: blend-out and finish trigger when playback reaches them
	 * (if the montage auto blends out) or when the duration runs out, whichever comes first.
	 * @param DurationMs Negative for no duration limit.
	 * @return The clamped end position.
	 */
	float UpdateProgress(const FMoverAnimMontageState& MontageState, float ExtractionEndPosition, const FMoverTimeStep& TimeStep, double StartSimTimeMs,
		double DurationMs, FAnimRootMotionSimDrivenProgress& InOutProgress);

	/** Makes the montage output entry for the substep TimeStep, for the game thread to follow. */
	FMoverSimDrivenMontageEntry MakeMontageOutputEntry(const FMoverAnimMontageState& MontageState, const FAnimRootMotionSimDrivenProgress& Progress,
		double StartTimeMs, const FMoverTimeStep& TimeStep);
}
