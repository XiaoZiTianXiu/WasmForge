// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimPose.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "EditorSubsystem.h"
#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "Rig/IKRigDataTypes.h"

#include "IKRetargetEvaluationSubsystem.generated.h"

#define UE_API IKRIGEDITOR_API

class UAnimSequence;
class UIKRetargeter;
class UIKRigDefinition;
class USkeletalMesh;

/** Awaitable result of UIKRetargetEvaluationSubsystem::RunBatchRetargetAsync. */
UCLASS(MinimalAPI)
class UAsyncFunctionResultIKRetargetBatchResults : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The result for each asset the batch handled, as UIKRetargetBatchOperation::RunBatchRetargetWithResults returns them. Valid once the
	 * result completes without an error. */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	TArray<FIKRetargetBatchAssetResult> Value;

	bool SetValue(TArray<FIKRetargetBatchAssetResult> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

// Evaluates IK Retargeters and IK Rigs from script without changing them: retarget a single pose or frames of an animation, or solve an
// IK Rig on a pose with goals, and read the result as an AnimPose (see AnimPoseExtensions for reading bones from it).
// Get it in Python with unreal.get_editor_subsystem(unreal.IKRetargetEvaluationSubsystem).
UCLASS(MinimalAPI)
class UIKRetargetEvaluationSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:

	/** Retarget a single pose from the source mesh to the target mesh with the given retargeter, and return the target pose.
	 * The pose is retargeted on its own, as the first frame of a playback, so ops that carry state from frame to frame (speed planting,
	 * stride warping, filters) start fresh, and overrides bound to curves use their default values. Use RetargetFrame() to match the batch
	 * retarget of an animation. The returned pose also carries SourcePose's curves, run through the retargeter's curve ops (Curve Remap and the
	 * others) as the batch retarget runs them.
	 * This is a synchronous call, like RunBatchRetarget; an asynchronous form will come with the batch retarget's.
	 * Raises a script error, and returns an empty pose, if there is no retargeter, a mesh is missing or has no skeleton, an override set does not exist, the
	 * retargeter would not run with these meshes (see UIKRetargeterController::ValidateRetargeter()), or SourcePose lacks a bone of the source mesh.
	 * Raises one, and reads nothing, if the retargeter, its IK Rigs or a mesh it would use is not available.
	 * @param Retargeter The IK Retargeter to run.
	 * @param SourcePose The pose to retarget, for the source mesh (for example from AnimPoseExtensions.get_anim_pose_at_frame()).
	 * @param OverrideSetNames The override sets to apply, as the batch retarget applies them (may be empty).
	 * @param SourceMesh The mesh to retarget from; if null, the source IK Rig's preview mesh, as the batch retarget uses.
	 * @param TargetMesh The mesh to retarget to; if null, the target IK Rig's preview mesh, as the batch retarget uses.
	 * @return The retargeted pose for the target mesh. */
	UFUNCTION(meta = (PythonCallable), Category = "IK Retarget")
	UE_EXPERIMENTAL(5.9, "The IK Retarget evaluation API is experimental and may change.")
	UE_API FAnimPose RetargetPose(
		UIKRetargeter* Retargeter,
		const FAnimPose& SourcePose,
		const TArray<FName>& OverrideSetNames,
		USkeletalMesh* SourceMesh = nullptr,
		USkeletalMesh* TargetMesh = nullptr) const;

	/** Retarget one frame of an animation with the given retargeter, exactly as the batch retarget does, and return the target pose.
	 * The frames before it are retargeted first, in order, so that ops that carry state from frame to frame (speed planting, stride warping,
	 * filters) give the same result as the batch retarget; a late frame of a long animation takes longer. To read many frames, call
	 * RetargetFrames() once rather than this for each frame. The pose also carries the animation's curves at that frame, run through the
	 * retargeter's curve ops as the batch retarget runs them (the batch then stores the curves an op changed as baked keys, so between those
	 * keys its curves can differ slightly). This is a synchronous call, like RunBatchRetarget.
	 * Raises a script error, and returns an empty pose, if there is no retargeter or animation, the animation has no skeleton, the frame is not in the animation, a mesh has no skeleton or is
	 * missing, an override set does not exist, or the retargeter would not run with these meshes (see UIKRetargeterController::ValidateRetargeter()).
	 * Raises one, and reads nothing, if the animation, the retargeter, its IK Rigs or a mesh it would use is not available.
	 * @param Retargeter The IK Retargeter to run.
	 * @param Sequence The source animation.
	 * @param FrameIndex The frame of the animation to retarget, from 0.
	 * @param OverrideSetNames The override sets to apply, as the batch retarget applies them (may be empty).
	 * @param SourceMesh The mesh to evaluate the animation on and retarget from; if null, the source IK Rig's preview mesh, as the batch retarget uses.
	 * @param TargetMesh The mesh to retarget to; if null, the target IK Rig's preview mesh, as the batch retarget uses.
	 * @return The retargeted pose for the target mesh. */
	UFUNCTION(meta = (PythonCallable), Category = "IK Retarget")
	UE_EXPERIMENTAL(5.9, "The IK Retarget evaluation API is experimental and may change.")
	UE_API FAnimPose RetargetFrame(
		UIKRetargeter* Retargeter,
		UAnimSequence* Sequence,
		const int32 FrameIndex,
		const TArray<FName>& OverrideSetNames,
		USkeletalMesh* SourceMesh = nullptr,
		USkeletalMesh* TargetMesh = nullptr) const;

	/** Retarget a range of frames of an animation with the given retargeter, exactly as the batch retarget does, and return the target pose of each.
	 * The animation is retargeted once, in order from frame 0, so that ops that carry state from frame to frame (speed planting, stride warping,
	 * filters) give the same result as the batch retarget; frames before StartFrame are retargeted but not returned. Every pose returned is
	 * held in memory, so for a long animation read it in ranges. Each pose also carries the animation's curves at its frame, run through the
	 * retargeter's curve ops as the batch retarget runs them (the batch then stores the curves an op changed as baked keys, so between those
	 * keys its curves can differ slightly). This is a synchronous call, like RunBatchRetarget; an asynchronous form will come with the batch
	 * retarget's.
	 * Raises a script error, and returns an empty array, if there is no retargeter or animation, the animation has no skeleton, the range is not in the animation, a mesh has no skeleton or is
	 * missing, an override set does not exist, or the retargeter would not run with these meshes (see UIKRetargeterController::ValidateRetargeter()).
	 * Raises one, and reads nothing, if the animation, the retargeter, its IK Rigs or a mesh it would use is not available.
	 * @param Retargeter The IK Retargeter to run.
	 * @param Sequence The source animation.
	 * @param StartFrame The first frame to return, from 0.
	 * @param EndFrame The last frame to return (included); -1 for the last frame of the animation.
	 * @param OverrideSetNames The override sets to apply, as the batch retarget applies them (may be empty).
	 * @param SourceMesh The mesh to evaluate the animation on and retarget from; if null, the source IK Rig's preview mesh, as the batch retarget uses.
	 * @param TargetMesh The mesh to retarget to; if null, the target IK Rig's preview mesh, as the batch retarget uses.
	 * @return The retargeted pose for the target mesh of each frame from StartFrame to EndFrame, in order. */
	UFUNCTION(meta = (PythonCallable), Category = "IK Retarget")
	UE_EXPERIMENTAL(5.9, "The IK Retarget evaluation API is experimental and may change.")
	UE_API TArray<FAnimPose> RetargetFrames(
		UIKRetargeter* Retargeter,
		UAnimSequence* Sequence,
		const int32 StartFrame,
		const int32 EndFrame,
		const TArray<FName>& OverrideSetNames,
		USkeletalMesh* SourceMesh = nullptr,
		USkeletalMesh* TargetMesh = nullptr) const;

	// UHT cannot parse an FTransform default, so the Python defaults of the two optional parameters are given as meta-data
	/** Solve an IK Rig on a pose with the given goals, and return the solved pose.
	 * Each goal is matched to a goal of the IK Rig by name and used as given (position, rotation, alphas and spaces). Goals of the IK Rig
	 * that are not given keep the bone where the input pose has it (an additive offset of zero). World-space goals are brought into the
	 * mesh's component space with ComponentToWorld, the transform the mesh would have in the world. A goal's SourceBone cannot be set from
	 * script, so goals with TransformSource Bone are not supported here.
	 * Raises a script error, and returns an empty pose, if there is no IK Rig, there is no mesh or it has no skeleton, the IK Rig cannot run on the mesh (see
	 * UIKRigController::ValidateIKRig()), InputPose lacks a bone of the mesh, or a goal is not a goal of the IK Rig.
	 * Raises one, and reads nothing, if the IK Rig or the mesh is not available.
	 * @param IKRig The IK Rig to solve.
	 * @param InputPose The pose to solve from, for the mesh; pass an empty AnimPose to start from the mesh's reference pose.
	 * @param Goals The goals to solve for, by name (may be empty).
	 * @param SkeletalMesh The mesh to solve on; if null, the IK Rig's own skeletal mesh.
	 * @param ComponentToWorld The world transform of the mesh, used to bring World-space goals into component space (identity by default).
	 * @return The solved pose for the mesh. */
	UFUNCTION(meta = (PythonCallable, SkeletalMesh = "None",
		ComponentToWorld = "(Rotation=(X=0.000000,Y=0.000000,Z=0.000000,W=1.000000),Translation=(X=0.000000,Y=0.000000,Z=0.000000),Scale3D=(X=1.000000,Y=1.000000,Z=1.000000))"),
		Category = "IK Rig")
	UE_EXPERIMENTAL(5.9, "The IK Retarget evaluation API is experimental and may change.")
	UE_API FAnimPose SolveIKRig(
		UIKRigDefinition* IKRig,
		const FAnimPose& InputPose,
		const TArray<FIKRigGoal>& Goals,
		USkeletalMesh* SkeletalMesh,
		const FTransform& ComponentToWorld) const;

	/** Run a batch animation retarget like UIKRetargetBatchOperation::RunBatchRetargetWithResults, without blocking the editor, and return
	 * a result to await (in Python, await it in an async function, or poll is_complete) whose value is the result for each asset, as
	 * RunBatchRetargetWithResults returns them. The batch duplicates its assets on the next editor frame, then retargets one animation per
	 * frame, and finishes (Animation Blueprints, curve ops, overwrites) on the frame after the last one; it produces the same assets as the
	 * synchronous batch.
	 * Raises a script error, duplicates nothing, and returns a result that has already failed with the same reason, if there is no IK
	 * Retargeter, no assets, or no source or target mesh (none given, and none on the IK Rigs), if Play In Editor is running, if an earlier
	 * asynchronous batch with the same IK Retargeter has not finished (await it first), or in every case
	 * RunBatchRetargetWithResults raises before it duplicates anything: a target path that is not in any content folder, a folder the copies
	 * would be created in that is not writable, a sequence that can only come out empty, or a retargeter that cannot retarget anything.
	 * The result fails with an error, and every copy the run made is deleted (as the Retarget Animations window does when it is cancelled), if
	 * the call is cancelled through the cancellation token its dispatcher installed (as a tool call has), if the result is completed by
	 * someone else (a script stops the run with set_error), if the IK Retargeter, its IK Rigs or a mesh is deleted or edited, or an undo or
	 * redo changes one of them or the copies, during the run, if Play In Editor starts, if a copy is saved before it is finished, or if the run
	 * creates nothing. A source asset, or its copy, that is deleted during the run does not stop it: that asset's result is Failed, with the
	 * reason, and its copy is deleted. Deleting a copy also deletes its file if it was saved during the run (an autosave, for example), and
	 * closes any editor open on it.
	 * @param Inputs a struct with all the inputs required to run a batch process
	 * @return the result to await; its value is the result for each asset the batch handled */
	UFUNCTION(meta = (PythonCallable), Category = "IK Batch Retarget")
	UE_EXPERIMENTAL(5.9, "The async batch retarget is experimental and may change.")
	UE_API UAsyncFunctionResultIKRetargetBatchResults* RunBatchRetargetAsync(const FIKRetargetBatchOperationInputs& Inputs);

	UE_API virtual void Deinitialize() override;
};

#undef UE_API
