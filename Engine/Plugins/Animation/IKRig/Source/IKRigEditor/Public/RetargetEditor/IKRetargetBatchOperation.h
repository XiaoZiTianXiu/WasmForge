// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorAnimUtils.h"
#include "Retargeter/RetargetOps/RetargetCurvesOp.h"

#include "IKRetargetBatchOperation.generated.h"

#define UE_API IKRIGEDITOR_API

class UIKRetargeter;
class UIKRigDefinition;
struct FScopedSlowTask;
class USkeletalMesh;
class UAnimationAsset;
class UAnimBlueprint;
class UAnimSequence;
class USkeleton;
class IAnimationDataModel;
class IAnimationDataController;
class UAsyncFunctionResultIKRetargetBatchResults;
struct FRawAnimSequenceTrack;
struct FRetargetProfile;

namespace UE::IKRigEditor::Private
{
	class FRetargetFrameEvaluator;
	struct FBatchRetargetAsyncRun;
}

struct FAdditiveRetargetSettings
{
	// the asset this operates on
	TObjectPtr<UAnimSequence> SequenceAsset;
	
	// the settings to save/restore before/after retargeting
	TEnumAsByte<EAdditiveAnimationType> AdditiveAnimType;
	TEnumAsByte<EAdditiveBasePoseType> RefPoseType;
	int32 RefFrameIndex;
	TObjectPtr<UAnimSequence> RefPoseSeq;
	
	void PrepareForRetarget(UAnimSequence* InSequenceAsset);
	void RestoreOnAsset() const;
};

// which skeleton are we referring to?
UENUM()
enum class ERetargetRootLockMode : uint8
{
	// Uses the "ForceRootLock" setting in the source animation
	FromSourceAnimation,
	// Force the root to be locked, regardless of whether the source animation has the root locked or not.
	ForceRootLocked,
	// Force the root to be unlocked, regardless of whether the source animation has the root locked or not.
	ForceRootUnlocked,
};

/// Data needed to run a batch "duplicate and retarget" operation on a set of animation assets
struct FIKRetargetBatchOperationContext
{
	
public:
	
	// The source assets to duplicate and retarget
	TArray<TWeakObjectPtr<UObject>> AssetsToRetarget;

	// Source mesh to use to copy animation FROM.
	USkeletalMesh* SourceMesh = nullptr;

	// Target mesh to use to copy animation TO.
	USkeletalMesh* TargetMesh = nullptr;

	// The retargeter used to copy animation
	UIKRetargeter* IKRetargetAsset = nullptr;

	// Rename rules for duplicated assets
	EditorAnimUtils::FNameDuplicationRule NameRule;

	// Any files with the same name will be overwritten instead of creating a new file with a numeric suffix.
	// This is useful when iterating on a batch process.
	bool bUseSourcePath = false;
	
	// Any files with the same name will be overwritten instead of creating a new file with a numeric suffix.
	// This is useful when iterating on a batch process.
	bool bOverwriteExistingFiles = false;

	// Duplicates and retargets any animation assets referenced by the input assets. For example, sequences in an animation blueprint or blendspace.
	bool bIncludeReferencedAssets = true;

	// Will not produce keys on bones that are not animated, reducing size on disk of the resulting files.
	bool bExportOnlyAnimatedBones = true;

	// Keep the additive animation sequence attributes on the retargeted results.
	// NOTE: results may not be WYSIWYG with the editor, but the behavior should remain intact.
	bool bRetainAdditiveFlags = true;

	// An array of property override sets to apply. These must be present in the supplied IK Retarget asset.
	TArray<FName> OverrideSetNames;

	// Reset all data (called when window re-opened
	void Reset()
	{
		SourceMesh = nullptr;
		TargetMesh = nullptr;
		IKRetargetAsset = nullptr;
		bIncludeReferencedAssets = true;
		NameRule.Prefix = "";
		NameRule.Suffix = "";
		NameRule.ReplaceFrom = "";
		NameRule.ReplaceTo = "";
		OverrideSetNames.Reset();
	}

	// Is the data configured in such a way that we could run the retarget?
	bool IsValid() const
	{
		// todo validate compatibility
		return SourceMesh && TargetMesh && IKRetargetAsset && (SourceMesh != TargetMesh);
	}
};

/** * Input data for running a batch animation retarget. 
 * Using a struct allows for future expansion without breaking existing Blueprint nodes.
 */
USTRUCT(BlueprintType)
struct FIKRetargetBatchOperationInputs
{
	GENERATED_BODY()

	/** A list of animation assets to retarget (sequences, blendspaces or montages) */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	TArray<FAssetData> AssetsToRetarget;

	/** The skeletal mesh with desired proportions to playback the assets to retarget */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	TObjectPtr<USkeletalMesh> SourceMesh = nullptr;

	/** The skeletal mesh to retarget the animation onto */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	TObjectPtr<USkeletalMesh> TargetMesh = nullptr;

	/** The IK Retargeter asset with IK Rigs appropriate for the source and target skeletal mesh */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	TObjectPtr<UIKRetargeter> IKRetargetAsset = nullptr;

	/** An array of names of the property override sets to apply to the retarget (must be stored in the IK Retarget Asset) */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	TArray<FName> InOverrideSetNames;

	/** A string to search for in the file name (replaced with "Replace" string) */
	UPROPERTY(BlueprintReadWrite, Category="Naming")
	FString Search = TEXT("");

	/** A string to replace with in the file name */
	UPROPERTY(BlueprintReadWrite, Category="Naming")
	FString Replace = TEXT("");

	/** A string to add to the start of the new file name */
	UPROPERTY(BlueprintReadWrite, Category="Naming")
	FString Prefix = TEXT("");

	/** A string to add at the end of the new file name */
	UPROPERTY(BlueprintReadWrite, Category="Naming")
	FString Suffix = TEXT("");

	/** A string containing the destination path for the retargeted assets. Ignored if bUseSourcePath is set to true.
	 * Either a package path (/Game/Retargeted) or the virtual path the Content Browser shows for it (/All/Game/Retargeted). A path under a
	 * mount point is used as it is; any other path is taken as a virtual path and converted to the package path it stands for. A virtual path
	 * that stands for more than one package path goes to the first, as in the Content Browser. */
	UPROPERTY(BlueprintReadWrite, Category="Pathing")
	FString TargetPath = TEXT("");

	/** Place the assets in the same folder as their source location instead of the given target path. */
	UPROPERTY(BlueprintReadWrite, Category="Pathing")
	bool bUseSourcePath = false;

	/** Whether to retarget animation assets referenced by the AssetsToRetarget */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	bool bIncludeReferencedAssets = true;

	/** Whether to overwrite any existing output files with the same name, or create new files with a unique name */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	bool bOverwriteExistingFiles = false;

	/** Keep the additive animation sequence attributes on the retargeted results.
	 * NOTE: results may not be WYSIWYG with the editor, but the behavior should remain intact. */
	UPROPERTY(BlueprintReadWrite, Category="IK Batch Retarget")
	bool bRetainAdditiveFlags = true;
};

/** What happened to one asset in a batch retarget. */
UENUM(BlueprintType)
enum class EIKRetargetBatchAssetStatus : uint8
{
	/** A retargeted copy was created (RetargetedAsset). */
	Retargeted,
	/** Left out before anything was duplicated; the reason says why. */
	Skipped,
	/** No copy was made; the reason says why. */
	Failed,
};

/** The result for one asset of a batch retarget (see UIKRetargetBatchOperation::RunBatchRetargetWithResults). */
USTRUCT(BlueprintType)
struct FIKRetargetBatchAssetResult
{
	GENERATED_BODY()

	/** the asset the batch was asked to retarget, or one a requested asset references */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	FAssetData SourceAsset;

	/** the retargeted copy; empty unless Status is Retargeted */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	FAssetData RetargetedAsset;

	/** the object path of the retargeted copy, in the form the target path was given: the virtual path the Content Browser shows for it
	 * (/All/Game/Retargeted/Walk.Walk) when the batch's TargetPath was a virtual path, its package path (/Game/Retargeted/Walk.Walk) otherwise.
	 * RetargetedAsset always holds the copy's package path. Empty unless Status is Retargeted. */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	FString RetargetedAssetPath;

	/** what happened to the asset */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	EIKRetargetBatchAssetStatus Status = EIKRetargetBatchAssetStatus::Skipped;

	/** why the asset was not retargeted; empty when it was */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	FString Reason;

	/** true if the asset was in the batch's inputs, false if the batch took it in because a requested asset references it */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	bool bWasRequested = true;
};

/** The IK Rigs and IK Retargeter that UIKRetargetBatchOperation::AutoGenerateRetargetAssets() set up, and the templates that matched. */
USTRUCT(BlueprintType)
struct FIKRetargetAutoGeneratedAssets
{
	GENERATED_BODY()

	/** the IK Rig for the source mesh */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	TObjectPtr<UIKRigDefinition> SourceIKRig = nullptr;

	/** the IK Rig for the target mesh */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	TObjectPtr<UIKRigDefinition> TargetIKRig = nullptr;

	/** the IK Retargeter from the source IK Rig to the target IK Rig */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	TObjectPtr<UIKRetargeter> Retargeter = nullptr;

	/** the characterization template that matched the source mesh's skeleton */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	FName SourceTemplateName = NAME_None;

	/** the characterization template that matched the target mesh's skeleton */
	UPROPERTY(BlueprintReadOnly, Category = "IK Batch Retarget")
	FName TargetTemplateName = NAME_None;
};

// Encapsulate ability to batch duplicate and retarget a set of animation assets
UCLASS(MinimalAPI, BlueprintType)
class UIKRetargetBatchOperation : public UObject
{
	GENERATED_BODY()
	
public:

	/* Convenience function to run a batch animation retarget from Blueprint / Python. This function will duplicate a list of
	 * AssetsToRetarget and use the supplied IK Retargeter to retarget the animation from the source to the target using the
	 * settings in the provided IK Retargeter asset.
	 * Raises a script error, before it duplicates anything, if none of the retargeter's ops can run (no op is enabled, or the enabled ones need
	 * IK Rigs that are missing or do not match the meshes), unless the batch only holds assets that need no retargeter, such as Animation Blueprints.
	 * An op that runs but cannot change the copies does not count: a Run IK Rig op whose IK Rig has no enabled solver, or a Remap Curves op that
	 * copies every curve and remaps none (a copy already holds the source's curves).
	 * Raises one too if the run creates nothing, including when the user cancels it, and names the retargeter if it could not be initialized
	 * with the meshes after the assets were duplicated (the copies are deleted then).
	 * Raises one, before it duplicates anything, if any sequence in the batch can only come out empty (it has no frames, or no skeleton),
	 * and names each one; remove them from the batch and run it again.
	 * Raises one, before it duplicates anything, if TargetPath is set (and bUseSourcePath is not) but is not in any content folder: it is not
	 * under a mount point, and is not a virtual path that stands for one.
	 * Raises one, before it duplicates anything, and names the folder, if a folder the copies would be created in is not writable: the folder TargetPath stands
	 * for (/Game when TargetPath is empty), or, with bUseSourcePath, the folder of any asset the batch would copy, the referenced ones included.
	 * Raises one, before it loads or duplicates anything, and names each one, if an asset the batch reads is not available: an asset in AssetsToRetarget, the
	 * IK Retargeter, its IK Rigs, or the meshes (SourceMesh and TargetMesh, or the IK Rigs' preview meshes they fall back to). It raises one
	 * too, before it duplicates anything, if an asset the batch would copy because a given one references it (a montage's sequences, an
	 * Animation Blueprint's parents and animations) is not available.
	 * TargetPath can be a virtual path, as the Content Browser shows it; the assets are created in the package path it stands for, and the
	 * list holds their package paths. To get their virtual paths, use RunBatchRetargetWithResults (run_batch_retarget_with_results in
	 * Python), which also returns each one's path in the form TargetPath was given.
	 * @param Inputs a struct with all the inputs required to run a batch process
	 * @return a list of new animation files created. Animation Blueprints are retargeted too, but are not part of the list.
	 */
	UFUNCTION(BlueprintCallable, Category=IKBatchRetarget)
	static UE_API TArray<FAssetData> RunBatchRetarget(const FIKRetargetBatchOperationInputs& Inputs);

	/** Run a batch animation retarget like RunBatchRetarget, and return what happened to each asset instead of only the new ones.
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
	UFUNCTION(meta = (PythonCallable), Category=IKBatchRetarget)
	static UE_API TArray<FIKRetargetBatchAssetResult> RunBatchRetargetWithResults(const FIKRetargetBatchOperationInputs& Inputs);

	/** Set up an IK Rig for each mesh and an IK Retargeter between them, as the Retarget Animations window's Auto Generate Retargeter does,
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
	UFUNCTION(meta = (PythonCallable), Category=IKBatchRetarget)
	UE_EXPERIMENTAL(5.9, "Auto-generating retarget assets from script is experimental and may change.")
	static UE_API FIKRetargetAutoGeneratedAssets AutoGenerateRetargetAssets(
		USkeletalMesh* SourceMesh,
		USkeletalMesh* TargetMesh,
		UIKRigDefinition* SourceIKRig,
		UIKRigDefinition* TargetIKRig,
		UIKRetargeter* Retargeter);

	/** * @deprecated This function is deprecated. Please use RunBatchRetarget which takes a FIKRetargetBatchOperationInputs struct. */
	UFUNCTION(
		BlueprintCallable, 
		Category=IKBatchRetarget, 
		meta=(
			DeprecatedFunction,
			DeprecationMessage="Use RunBatchRetarget instead. It uses a struct for better future-proofing and cleaner Blueprint graphs."
		)
	)
	UE_DEPRECATED(5.8, "DuplicateAndRetarget is deprecated. Use RunBatchRetarget instead.")
	static UE_API TArray<FAssetData> DuplicateAndRetarget(
		const TArray<FAssetData>& AssetsToRetarget,
		USkeletalMesh* SourceMesh,
		USkeletalMesh* TargetMesh,
		UIKRetargeter* IKRetargetAsset,
		const FString& Search = TEXT(""),
		const FString& Replace = TEXT(""),
		const FString& Prefix = TEXT(""),
		const FString& Suffix = TEXT(""),
		const FString& TargetPath = TEXT(""),
		const bool bUseSourcePath = false,
		const bool bIncludeReferencedAssets = true,
		const bool bOverwriteExistingFiles = false);
	
	// Actually run the process to duplicate and retarget the assets for the given context
	UE_API void RunRetarget(FIKRetargetBatchOperationContext& Context);

private:

	friend class UIKRetargetEvaluationSubsystem;
	friend struct UE::IKRigEditor::Private::FBatchRetargetAsyncRun;

	// RunBatchRetarget and RunBatchRetargetWithResults: script errors are named for InFunctionName; fills OutResults when it is given
	static TArray<FAssetData> RunBatchRetargetInternal(
		const FIKRetargetBatchOperationInputs& Inputs,
		const TCHAR* InFunctionName,
		TArray<FIKRetargetBatchAssetResult>* OutResults);

	// UIKRetargetEvaluationSubsystem::RunBatchRetargetAsync: refuses what RunBatchRetargetWithResults refuses, before anything is duplicated,
	// then runs the batch a step per editor frame (one animation per frame). Script errors and the result's errors are named for InFunctionName.
	static UAsyncFunctionResultIKRetargetBatchResults* RunBatchRetargetAsync(const FIKRetargetBatchOperationInputs& Inputs, const TCHAR* InFunctionName);

	// Stops every async batch that has not finished and completes its result with InReason. Called when the editor subsystem goes away.
	static void AbortAsyncBatches(const FString& InReason);

	// The batch a script function runs, as PrepareScriptBatch sets it up
	struct FScriptBatch
	{
		FIKRetargetBatchOperationContext Context;
		// rooted, with its asset lists filled; null when PrepareScriptBatch refused the batch
		UIKRetargetBatchOperation* BatchOperation = nullptr;
		// the asset each input loaded, in the order of the inputs (null for one that could not be loaded)
		TArray<const UObject*> InputObjects;
		bool bTargetPathIsVirtual = false;
	};

	// The checks the script functions make before anything is duplicated, in this order: the target path, the writable folders, the animations
	// that would come out empty, and a retargeter that cannot retarget anything. Logs why and returns the reason (for the script error, after
	// the function's name) when it refuses the batch; otherwise returns an empty string and fills OutBatch.
	static FString PrepareScriptBatch(const FIKRetargetBatchOperationInputs& Inputs, FScriptBatch& OutBatch);

	// The result for each asset of a script batch that ran, in the order RunBatchRetargetWithResults gives them
	void GetScriptResults(const FIKRetargetBatchOperationInputs& Inputs, const FScriptBatch& InBatch, TArray<FIKRetargetBatchAssetResult>& OutResults) const;

	// The first step of RunRetarget: records the requested assets and fills the asset lists. Returns the number of assets to retarget.
	int32 BeginRun(const FIKRetargetBatchOperationContext& Context);

	// The steps of RetargetAssets, in its order. Each returns false if the user cancelled, and RetargetAssets stops there.
	// Clears the duplicates' bone tracks and transform curves, and moves them onto the target skeleton
	bool PrepareDuplicatesForRetarget(const FIKRetargetBatchOperationContext& Context, FScopedSlowTask& Progress, TArray<FAdditiveRetargetSettings>& OutSettingsToRestore);
	// Initializes the processor the batch retargets with; returns false, and logs why, if it does not initialize
	static bool InitializeBatchProcessor(const FIKRetargetBatchOperationContext& Context, FRetargetProfile& OutProfile, FIKRetargetProcessor& OutProcessor);
	// Retargets every frame of one source sequence into its duplicate (the step ConvertAnimation takes for each)
	bool ConvertSequence(FIKRetargetProcessor& InProcessor, UE::IKRigEditor::Private::FRetargetFrameEvaluator& InEvaluator, TArray<FRawAnimSequenceTrack>& InOutBoneTracks,
		UAnimSequence& InSourceSequence, UAnimSequence& InTargetSequence, FScopedSlowTask& Progress);
	// Restores the additive settings, retargets the Animation Blueprints and applies the curve ops
	void FinishRetargetAssets(const FIKRetargetBatchOperationContext& Context, const FIKRetargetProcessor& InProcessor, const TArray<FAdditiveRetargetSettings>& InSettingsToRestore, FScopedSlowTask& Progress);

	// records an asset whose copy an async run lost, once, so its result is Failed with the reason
	void RecordFailedAsset(const UObject* InAsset, const FString& InReason);

	// Ends a run that duplicated its assets and then could not retarget them (the retargeter could not be initialized): every asset fails with
	// InReason, the copies are deleted, and the batch window says why.
	void FailRunWithoutRetargeting(const FString& InReason);

	// The result for each asset the last RunRetarget handled, requested ones first, each with the asset it is for (compared, never read).
	// Call after RunRetarget.
	void GetAssetResults(TArray<TPair<const UObject*, FIKRetargetBatchAssetResult>>& OutResults) const;

	// records an asset GenerateAssetLists leaves out, once
	void RecordSkippedAsset(const UObject* InAsset, const FString& InReason);

	UE_API void Reset();

	// Initialize set of referenced assets to retarget.
	// @return	Number of assets that need retargeting. 
	UE_API int32 GenerateAssetLists(const FIKRetargetBatchOperationContext& Context);

	// The sequences in the asset lists that can only come out empty, each as "Name (reason)". Call after GenerateAssetLists.
	UE_API TArray<FString> GetAnimationsThatWouldComeOutEmpty() const;

	// Duplicate all the assets to retarget
	UE_API void DuplicateRetargetAssets(const FIKRetargetBatchOperationContext& Context, FScopedSlowTask& Progress);

	// Retarget skeleton and animation on all the duplicates
	UE_API void RetargetAssets(const FIKRetargetBatchOperationContext& Context, FScopedSlowTask& Progress);

	// Convert animation on all the duplicates
	UE_API void ConvertAnimation(const FIKRetargetBatchOperationContext& Context, FIKRetargetProcessor& OutProcessor, FScopedSlowTask& Progress);

	// Apply any curve operations on all the duplicates
	UE_API void ApplyCurveOps(const FIKRetargetBatchOperationContext& Context, const FIKRetargetProcessor& InProcessor, FScopedSlowTask& Progress);

	// Replace existing assets (optional)
	UE_API void OverwriteExistingAssets(const FIKRetargetBatchOperationContext& Context, FScopedSlowTask& Progress);

	// Output notifications of results
	UE_API void NotifyUserOfResults(const FIKRetargetBatchOperationContext& Context, FScopedSlowTask& Progress) const;

	// Generate list of newly created assets to report to user
	UE_API void GetNewAssets(TArray<UObject*>& NewAssets) const;

	// If user cancelled half way, cleanup all the duplicated assets
	UE_API void CleanupIfCancelled(const FScopedSlowTask& Progress) const;

	// Set the processed curve data into the target animation sequence.
	// Curves not modified by any op are copied directly from source to preserve tangents and exact key times.
	UE_API void AddCurveValuesToAnimSequence(const UAnimSequence* InSourceSequence, USkeleton* InSourceSkeleton, USkeleton* InTargetSkeleton,
		const FIKRetargetCurvesOpBase::FCurveData& InCurveMetaData, const FIKRetargetCurvesOpBase::FFrameValues& InCurveValuesPerFrame,
		const FIKRetargetCurvesOpBase::FFrameValues& InOriginalCurveValuesPerFrame, const FFrameRate& InFrameRate,
		const TArray<FFrameTime>& InFrameTimes, bool bInShouldTransact, IAnimationDataController& OutTargetSeqController) const;

	
	// Lists of assets to retarget. Populated from selection during init
	TArray<UAnimationAsset*>	AnimationAssetsToRetarget;
	TArray<UAnimBlueprint*>		AnimBlueprintsToRetarget;

	// Lists of original assets map to duplicate assets
	TMap<UAnimationAsset*, UAnimationAsset*>	DuplicatedAnimAssets;
	TMap<UAnimBlueprint*, UAnimBlueprint*>		DuplicatedBlueprints;

	TMap<UAnimationAsset*, UAnimationAsset*>	RemappedAnimAssets;

	// For the per-asset results of the last run, each asset with its asset data read while it was loaded (an overwrite in the source folder
	// deletes the source, so the pointer is only compared, never read, after the run): the requested assets, the assets GenerateAssetLists put
	// in the lists (before they are replaced by their copies), and the ones it left out with the reason
	struct FBatchAssetRecord
	{
		const UObject* Asset = nullptr;
		FAssetData Data;
		FString SkipReason;
	};
	TArray<FBatchAssetRecord> RequestedAssets;
	TArray<FBatchAssetRecord> SourceAssets;
	TArray<FBatchAssetRecord> SkippedAssets;
	// the assets whose copy an async run deleted because the asset or its copy was deleted during the run, with the reason
	TArray<FBatchAssetRecord> FailedAssets;
	// why the last run retargeted nothing after duplicating its assets (see FailRunWithoutRetargeting); empty if it did not stop that way
	FString RunFailure;
};

#undef UE_API
