// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "RigMapperCrossRigPose.h"

#define UE_API RIGMAPPEREDITOR_API

class UAnimSequence;
class UControlRig;
class USkeletalMeshComponent;

/**
 * FRigMapperPoseCapture
 *
 * Fills the pose library's buffers from live editor state. Capture only: nothing here fits weights,
 * touches the definition, or rebuilds the graph - that is Phase 2, and it reads committed pairs,
 * never the live buffers.
 *
 * Three providers, matching the posing workflows:
 *
 * - Curves: the evaluated curve buffer of a preview component. What the source rig is actually
 *   emitting right now, after retargeting, additives and blending - the same buffer the preview
 *   evaluator reads, so a captured source pose is exactly what the definition would see.
 *
 * - AnimFrame: a single animation sequence sampled at a time, for replaying an authored expression
 *   without needing it playing in a preview scene.
 *
 * - ControlRigControls: current control values of a ControlRig hierarchy (the Face Control Board),
 *   expanded to per-channel names with the same suffix vocabulary as the rig descriptor builder, so
 *   captured names join against descriptors and definitions. Reads the hierarchy's CURRENT values:
 *   pose the rig first (Sequencer scrub, control board manipulation), then capture.
 *
 * TargetReference and TargetMapped are separate entry points and separate buffers. Mapped is fed by
 * the preview evaluator's last output; reference is fed by hand-posed state. See
 * FRigMapperPoseLibrary's invariant.
 */
class FRigMapperPoseCapture
{
public:
	/**
	 * Capture a component's evaluated curves into the given buffer.
	 *
	 * @param InComponent   Component to read. Its anim instance must have ticked to the intended pose.
	 * @param OutBuffer     Buffer to fill (Source or TargetReference - see the class comment).
	 * @param OutError      Receives why the capture was rejected.
	 * @return True when at least one curve was captured. On false, OutBuffer is unchanged.
	 */
	static UE_API bool CaptureFromComponentCurves(
		const USkeletalMeshComponent* InComponent,
		FRigMapperPoseSnapshot& OutBuffer,
		FString& OutError);

	/**
	 * Sample an animation sequence's curves at a time into the given buffer.
	 *
	 * @param InSequence    Sequence to sample.
	 * @param InTimeSeconds Position in seconds; clamped to the sequence's play length.
	 * @param OutBuffer     Buffer to fill.
	 * @param OutError      Receives why the capture was rejected.
	 * @return True when at least one curve was captured. On false, OutBuffer is unchanged.
	 */
	static UE_API bool CaptureFromAnimSequence(
		const UAnimSequence* InSequence,
		float InTimeSeconds,
		FRigMapperPoseSnapshot& OutBuffer,
		FString& OutError);

	/**
	 * Read a ControlRig's current control values into the given buffer.
	 *
	 * Reads current hierarchy values and does NOT tick the rig: the caller poses first (Sequencer,
	 * control board), then captures. Does not tick or evaluate the ControlRig.
	 *
	 * @param InControlRig  Rig to read.
	 * @param OutBuffer     Buffer to fill.
	 * @param OutError      Receives why the capture was rejected.
	 * @return True when at least one control channel was captured. On false, OutBuffer is unchanged.
	 */
	static UE_API bool CaptureFromControlRig(
		const UControlRig* InControlRig,
		FRigMapperPoseSnapshot& OutBuffer,
		FString& OutError);

	/**
	 * Feed the mapped buffer from evaluator output. The ONLY writer the mapped buffer should have.
	 *
	 * Kept separate from the three providers above so a call site cannot accidentally pass the
	 * evaluator's curves through the same path as a hand-posed reference.
	 */
	static UE_API void CaptureMappedPose(
		const TMap<FName, float>& InMappedCurves,
		FRigMapperPoseSnapshot& OutMappedBuffer);
};

#undef UE_API
