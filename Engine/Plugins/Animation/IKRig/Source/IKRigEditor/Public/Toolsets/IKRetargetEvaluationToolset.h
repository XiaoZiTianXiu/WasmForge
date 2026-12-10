// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargetEvaluationSubsystem.h"
#include "RigEditor/IKRigController.h"
#include "RigEditor/IKRigPythonEmitter.h"
#include "Rig/IKRigDataTypes.h"
#include "RigEditor/IKRigDefinitionFactory.h"

#include "IKRetargetEvaluationToolset.generated.h"

/**
 * AI tools that run IK Rigs and IK Retargeters without changing them (retarget a pose or frames of an animation, solve an IK Rig), run a
 * batch retarget that creates retargeted copies of animations, set up IK Rigs and a retargeter for two meshes, and generate or check Python
 * scripts that rebuild an IK Rig or IK Retargeter. A tool raises a script error if an asset it is given cannot be read.
 * Generated from the script API by the IK Rig toolset generator; keep in step with the controllers.
 */
UCLASS(MinimalAPI)
class UIKRetargetEvaluationToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Retarget a single pose from the source mesh to the target mesh with the given retargeter, and return the target pose.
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
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static FAnimPose RetargetPose(UIKRetargeter* Retargeter, const FAnimPose& SourcePose, const TArray<FName>& OverrideSetNames, USkeletalMesh* SourceMesh = nullptr, USkeletalMesh* TargetMesh = nullptr);

	/**
	 * Retarget one frame of an animation with the given retargeter, exactly as the batch retarget does, and return the target pose.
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
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static FAnimPose RetargetFrame(UIKRetargeter* Retargeter, UAnimSequence* Sequence, const int32 FrameIndex, const TArray<FName>& OverrideSetNames, USkeletalMesh* SourceMesh = nullptr, USkeletalMesh* TargetMesh = nullptr);

	/**
	 * Retarget a range of frames of an animation with the given retargeter, exactly as the batch retarget does, and return the target pose of each.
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
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FAnimPose> RetargetFrames(UIKRetargeter* Retargeter, UAnimSequence* Sequence, const int32 StartFrame, const int32 EndFrame, const TArray<FName>& OverrideSetNames, USkeletalMesh* SourceMesh = nullptr, USkeletalMesh* TargetMesh = nullptr);

	/**
	 * Solve an IK Rig on a pose with the given goals, and return the solved pose.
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
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read", SkeletalMesh = "None", ComponentToWorld = "(Rotation=(X=0.000000,Y=0.000000,Z=0.000000,W=1.000000), Translation=(X=0.000000,Y=0.000000,Z=0.000000), Scale3D=(X=1.000000,Y=1.000000,Z=1.000000))"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static FAnimPose SolveIKRig(UIKRigDefinition* IKRig, const FAnimPose& InputPose, const TArray<FIKRigGoal>& Goals, USkeletalMesh* SkeletalMesh, const FTransform& ComponentToWorld);

	/**
	 * Run a batch animation retarget like UIKRetargetBatchOperation::RunBatchRetargetWithResults, without blocking the editor, and return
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
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static UAsyncFunctionResultIKRetargetBatchResults* RunBatchRetargetAsync(const FIKRetargetBatchOperationInputs& Inputs);

	/**
	 * Run a batch animation retarget like RunBatchRetarget, and return what happened to each asset instead of only the new ones.
	 * There is one result per asset the batch handled: the requested assets in the order given (an asset given twice gets one result), then
	 * the assets they reference that the batch took in (bWasRequested is false for those). Each says whether a retargeted copy was made, and
	 * which, or why not: an asset that could not be loaded, is not an animation asset or Animation Blueprint, or is an Animation Blueprint with
	 * no compiled class is skipped before anything is duplicated; an asset that could not be duplicated fails. A result reports the asset as
	 * it was when the batch started, so it is there even when the run deleted it to put the copy in its place (overwrite in the source folder).
	 * Raises a script error, and returns no results, in the same cases RunBatchRetarget does: a sequence that can only come out empty, a
	 * retargeter none of whose ops can run, a target path that is not in any content folder, a folder the copies would be created in that is
	 * not writable, an asset it reads or would copy that is in a folder no one may see, or a run that creates nothing (including a cancelled one). A run where only some assets are skipped or fail does not raise; read the results.
	 * If the retargeter cannot be initialized with the meshes after the assets were duplicated, it raises, deletes the copies, and returns
	 * each asset as Failed with the reason.
	 * When TargetPath is a virtual path, as the Content Browser shows it, each result's RetargetedAssetPath is the copy's virtual object path;
	 * otherwise it is the copy's package object path. RetargetedAsset and SourceAsset always hold package paths, so they load.
	 * @param Inputs a struct with all the inputs required to run a batch process
	 * @return the result for each asset the batch handled */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static TArray<FIKRetargetBatchAssetResult> RunBatchRetargetWithResults(const FIKRetargetBatchOperationInputs& Inputs);

	/**
	 * Set up an IK Rig for each mesh and an IK Retargeter between them, as the Retarget Animations window's Auto Generate Retargeter does,
	 * in assets the caller made: create them with AssetTools.create_asset (IKRigDefinitionFactory, IKRetargetFactory) to save them with
	 * EditorAssetLibrary, or with unreal.new_object to keep them in memory, for RunBatchRetarget. Each IK Rig gets the mesh, and the retarget
	 * chains and full body IK of the characterization template that fits its skeleton; the retargeter gets the two IK Rigs, the default ops
	 * with chains mapped by exact name, a target retarget pose aligned to the source, root motion and pinned IK bones set up, and the IK pass off.
	 * Raises a script error, and changes nothing, if a mesh or an asset is not available, a mesh is missing or has no skeleton, an asset is missing, the same IK Rig is passed for
	 * both meshes, an IK Rig is already set up (it has a mesh, retarget chains, solvers or goals) or the retargeter already has IK Rigs, a current
	 * profile or override sets (which would change the generated ops' settings), no
	 * characterization template fits a mesh's skeleton, or no target chain has a source chain of the same name (so no motion would carry over).
	 * Raises one too if the set-up retargeter would not run between the meshes (see UIKRetargeterController::ValidateRetargeter()); that is
	 * only known once it is set up, so the assets keep the setup.
	 * Warnings say when an IK Rig's full body IK could not be set up fully (the retargeter does not use it, since its IK pass is off), name the
	 * template's limb chains a skeleton lacks (its IK Rig has no chain or goal for them), and name
	 * any enabled op that cannot run with the meshes, which has no effect (with no pelvis bone, the Pelvis Motion op), and anything else
	 * validation warns about (a pinned bone the target skeleton does not have, for one). Bone names from the template are resolved onto
	 * skeletons whose bone names share a prefix, as the characterizer matches them.
	 * @param SourceMesh the mesh to retarget animation from
	 * @param TargetMesh the mesh to retarget animation to
	 * @param SourceIKRig a new, empty IK Rig to set up for the source mesh
	 * @param TargetIKRig a new, empty IK Rig to set up for the target mesh
	 * @param Retargeter a new IK Retargeter, with no IK Rigs, to set up between them
	 * @return the set-up assets and the templates that matched; empty if it raised */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static FIKRetargetAutoGeneratedAssets AutoGenerateRetargetAssets(USkeletalMesh* SourceMesh, USkeletalMesh* TargetMesh, UIKRigDefinition* SourceIKRig, UIKRigDefinition* TargetIKRig, UIKRetargeter* Retargeter);

	/**
	 * Generate a Python script that creates a new IK Rig and rebuilds InIKRig into it through the IK Rig controller and its solver controllers:
	 * preview mesh, excluded bones, retarget root and root motion bone, goals and their settings, solvers (type, start and end bone, connected goals,
	 * settings, goal settings and bone settings, enabled), retarget chains, and the asset's other editable properties that differ from their defaults.
	 * Raises a script error, and returns no lines, if InIKRig is None, or InPackagePath and InAssetName do not name a valid package in a mounted
	 * content folder.
	 * @param InIKRig the IK Rig to rebuild
	 * @param InPackagePath the folder the script creates the new IK Rig in, for example "/Game/Rebuilt"
	 * @param InAssetName the name of the new IK Rig; the script raises if an asset of that name is already in the folder
	 * @return the lines of the script */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FString> GenerateIKRigPythonCommands(const UIKRigDefinition* InIKRig, const FString& InPackagePath, const FString& InAssetName);

	/**
	 * List the settings of InIKRig that the script GenerateIKRigPythonCommands makes cannot set, each as "<property path>: <reason>" (the same
	 * settings the script names in comments). Empty if the script sets everything it knows of.
	 * Raises a script error, and returns nothing, if InIKRig is None.
	 * @param InIKRig the IK Rig to check
	 * @return a line for each setting that cannot be set */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FString> GetIKRigUnsettableFields(const UIKRigDefinition* InIKRig);

	/**
	 * Generate a Python script that creates a new IK Retargeter and rebuilds InRetargeter into it through the IK Retargeter controller and its op
	 * controllers: source and target IK Rigs and preview meshes, the asset's other editable properties that differ from their defaults, retarget poses
	 * (root offset and bone rotation offsets) and the current poses, the op stack in order (type, name, parent, IK Rig and settings), the chain
	 * mapping of each op, variables (type and default value) and override sets (parent, active by default, property overrides, their values and
	 * bindings). Retarget profiles stored on the asset, and the container type and default value of a variable that holds an array, set or map,
	 * cannot be set from a script and are named in comments.
	 * Raises a script error, and returns no lines, if InRetargeter is None, or InPackagePath and InAssetName do not name a valid package in a
	 * mounted content folder.
	 * @param InRetargeter the IK Retargeter to rebuild
	 * @param InPackagePath the folder the script creates the new IK Retargeter in, for example "/Game/Rebuilt"
	 * @param InAssetName the name of the new IK Retargeter; the script raises if an asset of that name is already in the folder
	 * @return the lines of the script */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FString> GenerateRetargeterPythonCommands(const UIKRetargeter* InRetargeter, const FString& InPackagePath, const FString& InAssetName);

	/**
	 * List the settings of InRetargeter that the script GenerateRetargeterPythonCommands makes cannot set, each as "<property path>: <reason>"
	 * (the same settings the script names in comments). Empty if the script sets everything it knows of.
	 * Raises a script error, and returns nothing, if InRetargeter is None.
	 * @param InRetargeter the IK Retargeter to check
	 * @return a line for each setting that cannot be set */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FString> GetRetargeterUnsettableFields(const UIKRetargeter* InRetargeter);

	/**
	 * Compare two IK Rigs property by property (skeleton, goals, solvers with their settings, retarget definition and the other properties), and
	 * list each difference as "<property path>: <value in InIKRig> | <value in InOtherIKRig>". See the class comment for what is ignored.
	 * Raises a script error, and returns nothing, if either IK Rig is None.
	 * @param InIKRig an IK Rig, for example the original
	 * @param InOtherIKRig the IK Rig to compare it with, for example the one a generated script made
	 * @return the differences; empty if the IK Rigs are equal */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FString> CompareIKRigs(const UIKRigDefinition* InIKRig, const UIKRigDefinition* InOtherIKRig);

	/**
	 * Compare two IK Retargeters property by property (IK Rigs, preview meshes, retarget poses, ops with their settings, profiles, override sets,
	 * variables and the other properties), and list each difference as "<property path>: <value in InRetargeter> | <value in InOtherRetargeter>".
	 * See the class comment for what is ignored.
	 * Raises a script error, and returns nothing, if either IK Retargeter is None.
	 * @param InRetargeter an IK Retargeter, for example the original
	 * @param InOtherRetargeter the IK Retargeter to compare it with, for example the one a generated script made
	 * @return the differences; empty if the IK Retargeters are equal */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_EXPERIMENTAL(5.9, "The IK Rig and IK Retargeter AI tools that wrap experimental script functions are experimental and may change.")
	static TArray<FString> CompareRetargeters(const UIKRetargeter* InRetargeter, const UIKRetargeter* InOtherRetargeter);
};
