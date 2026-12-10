// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "RetargetEditor/IKRetargeterPoseGenerator.h"
#include "Retargeter/IKRetargeter.h"

#include "IKRetargeterController.generated.h"

#define UE_API IKRIGEDITOR_API

struct FRetargetGlobalSettings;
struct FTargetRootSettings;
struct FTargetChainSettings;
struct FIKRetargetPose;
struct FIKRetargetOpBase;
enum class ERetargetSourceOrTarget : uint8;
enum class ERetargetAutoAlignMethod : uint8;
class FIKRetargetEditorController;
class URetargetChainSettings;
class UIKRigDefinition;
class UIKRetargeter;
class USkeletalMesh;
class UPoseAsset;
class UAnimSequence;
class UIKRigStructViewer;

struct FEdGraphPinType;

// used to index into the map of cached struct viewers in the editor
UENUM()
enum class ERetargetStructViewerMode : uint8
{
	Settings,
	OverrideSets
};
// A type of retarget op that can be added to the stack, as listed by UIKRetargeterController::GetRetargetOpTypes()
USTRUCT(BlueprintType)
struct FIKRetargetOpTypeInfo
{
	GENERATED_BODY()

	// the full path of the op's UStruct type, the form AddRetargetOp() takes, for example "/Script/IKRig.IKRetargetPinBoneOp"
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	FString OpType;

	// the name a new op of this type is given in the stack, for example "Pin Bones"
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	FName DefaultName = NAME_None;

	// the type of op that an op of this type must be parented to (in the form of OpType), or empty if it goes at the top level of the stack
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	FString ParentOpType;

	// true if the stack can only hold one op of this type
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	bool bIsSingleton = false;

	// true if other ops can be parented to an op of this type
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	bool bCanHaveChildOps = false;
};

// What UIKRetargeterController::ValidateRetargeter() found when it set the retargeter up to run between two skeletal meshes.
USTRUCT(BlueprintType)
struct FIKRetargeterValidationReport
{
	GENERATED_BODY()

	// true if retargeting between the meshes would do something: the retargeter was set up and at least one enabled op is ready to run
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	bool bIsReady = false;

	// the skeletal mesh animation would be retargeted from (null if there was none)
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	TObjectPtr<USkeletalMesh> SourceSkeletalMesh = nullptr;

	// the skeletal mesh animation would be retargeted to (null if there was none)
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	TObjectPtr<USkeletalMesh> TargetSkeletalMesh = nullptr;

	// the enabled ops that would not run with these meshes, in stack order: they could not be set up, or the op they are parented to is
	// disabled or could not be set up
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	TArray<FName> OpsThatCannotRun;

	// errors from setting the retargeter up (a missing mesh, or an op that cannot run), and why it is not ready when it is not
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	TArray<FString> Errors;

	// warnings from setting the retargeter up: problems that leave part of it without effect
	UPROPERTY(BlueprintReadOnly, Category = "IK Retarget")
	TArray<FString> Warnings;
};

// A stateless singleton (1-per-asset) class used to make modifications to a UIKRetargeter asset.
// Use UIKRetargeter.GetController() to get the controller for the asset you want to modify.  
UCLASS(MinimalAPI, BlueprintType, hidecategories = UObject)
class UIKRetargeterController : public UObject
{
	GENERATED_BODY()

public:

	UE_API UIKRetargeterController();

	// UObject
	UE_API virtual void PostInitProperties() override;
	
	// Get access to the retargeter asset.
	// Warning: Do not make modifications to the asset directly. Using the controller API guarantees correctness.
	UE_API UIKRetargeter* GetAsset() const;
  
private:
	
	// The actual asset that this Controller modifies. This is the only field this class should have.
	TObjectPtr<UIKRetargeter> Asset = nullptr;

public:

	//
	// GENERAL PUBLIC/SCRIPTING API
	//
	
	/** Get the controller for the given retargeter asset
	 * @param InRetargeterAsset an IK Retarget asset
	 * @return the controller with an API for modifying the given retarget asset */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe, DisplayName = "Get IK Retarget Controller"))
	static UE_API UIKRetargeterController* GetController(const UIKRetargeter* InRetargeterAsset);
	
	/** Set the IK Rig to use as the source or target (to copy animation FROM/TO)
	 * The ops that use their own target IK Rig keep it. In the editor, setting the IK Rig asks whether to assign it to all ops; a call from a script
	 * does not ask, so call AssignIKRigToAllOps to do that.
	 * Raises a script error, and changes nothing, if the editor's asset reference filter does not let this retargeter reference the IK Rig (the
	 * asset pickers in the editor would not offer it). Passing None, or the IK Rig the retargeter already has, is always allowed. The filter can
	 * only be asked on the game thread, so called on another thread while a filter is bound, it raises and changes nothing.
	 * The IK Rig's preview mesh is copied to the retargeter, unless the filter does not let the retargeter reference the mesh: then the IK Rig is
	 * still set, the retargeter keeps showing the preview mesh it showed (storing it as its own preview mesh if it came from the previous IK
	 * Rig), and a warning naming the mesh and the reason is logged (no script error is raised). If it showed none, no preview mesh is set.
	 * Raises a script error, and changes nothing, if the IK Rig or its preview mesh is not available.
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @param the IK Rig asset to apply as either the "Source" (to copy FROM) or "Target" (to copy TO)*/
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe, DisplayName = "Set IK Rig"))
	UE_API void SetIKRig(const ERetargetSourceOrTarget SourceOrTarget, UIKRigDefinition* IKRig) const;
	
	/** Get either source or target IK Rig
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @return the IK Rig asset associated with either the Source or Target of the IK Retargeter */ 
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe, DisplayName = "Get IK Rig"))
	UE_API const UIKRigDefinition* GetIKRig(const ERetargetSourceOrTarget SourceOrTarget) const;
	
	/** Get all target IK Rigs referenced by all ops
	 * @return an array of all target IK Rig assets associated with all the ops in the stack */ 
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API TArray<UIKRigDefinition*> GetAllTargetIKRigs() const;

	/** Set the preview skeletal mesh for either source or target
	* Raises a script error, and changes nothing, if the editor's asset reference filter does not let this retargeter reference the mesh (the
	* asset pickers in the editor would not offer it), or, while a filter is bound, if called on another thread than the game thread.
	* Passing None, or the preview mesh the retargeter already stores, is always allowed.
	* It also raises, and changes nothing, if the mesh is not available.
	* @param SourceOrTarget an enum specifying either "Source" or "Target"
	* @param InPreviewMesh a skeletal mesh asset to use as the preview mesh in the retarget editor (may be used on other meshes at runtime) */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void SetPreviewMesh(const ERetargetSourceOrTarget SourceOrTarget, USkeletalMesh* InPreviewMesh) const;
	
	/** Get the preview skeletal mesh
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @return the skeletal mesh asset currently being used as a preview mesh */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API USkeletalMesh* GetPreviewMesh(const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Check whether the retargeter can retarget between two skeletal meshes, and if not why, by setting it up the way the IK Retarget editor,
	 * the animation nodes and the batch retarget do. The report has the errors and warnings that setup logs (the ones the IK Retarget editor
	 * shows in its output log), the enabled ops that could not be set up, and whether any enabled op is ready to run. An op whose type no longer
	 * exists, or an IK Rig that a Run IK Rig op runs with a solver whose type no longer exists, is an error, and the retargeter is not
	 * set up while there is one. It checks the asset's
	 * own settings: override sets that a caller applies at runtime are not taken into account. Problems with the retargeter are returned in
	 * the report and raise no script error. The asset is not changed.
	 * It raises a script error, and returns a report that is not ready and has the reason as its error, if an asset the check would read is not
	 * available: the meshes, the retargeter's IK Rigs and their preview meshes, or the IK Rig of an op.
	 * @param SourceMesh the mesh to retarget from; if null, the source preview mesh (see GetPreviewMesh())
	 * @param TargetMesh the mesh to retarget to; if null, the target preview mesh (see GetPreviewMesh())
	 * @return what the check found */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FIKRetargeterValidationReport ValidateRetargeter(USkeletalMesh* SourceMesh = nullptr, USkeletalMesh* TargetMesh = nullptr) const;

	//
	// RETARGET OPS PUBLIC/SCRIPTING API
	//

	/** Add a new retarget op of the given type to the bottom of the stack. Returns the stack index, or -1 if the op was not added.
	 * A type that is not found, is not a retarget op, or is abstract also raises a script error.
	 * So does an op that runs under a parent op (ie Retarget IK Goals under Run IK Rig) when the stack has no op of that parent type: add the parent op first.
	 * So does a second op of a type the stack holds only one of (a singleton, such as Remap Curves), with an error that says so.
	 * @param InIKRetargetOpType: the full package path of the UStruct type, ie /Script/IKRig.IKRetargetPinBoneOp */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget")
	UE_API int32 AddRetargetOp(const FString InIKRetargetOpType) const;

	/** Remove the retarget op at the given stack index
	 * NOTE: if this op is a parent, all it's children will be removed as well
	 * @param InOpIndex: the index of the op to remove
	 * @return true if op was found and removed, false otherwise */ 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget")
	UE_API bool RemoveRetargetOp(const int32 InOpIndex) const;

	/** Remove all ops in the stack.
	 * @return true if any ops were removed, false otherwise */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API bool RemoveAllOps() const;

	/** Set the name of the op at the given index in the stack.
	 * @param InName the new name to use
	 * @param InOpIndex the index of the op to be renamed
	 * @return the new name of the op (after it's made unique) */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API FName SetOpName(const FName InName, const int32 InOpIndex) const;
	
	/** Get the name of the op at the given index in the stack.
	 * @param InOpIndex the index of the op to get the name of
	 * @return the name of the op. Raises a script error, and returns None, if there is no op at the index. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API FName GetOpName(const int32 InOpIndex) const ;

	/** Set the name of the op to parent this op to
	 * Children ops are forced to execute before their parent
	 * @param InChildOpName the op to be parented
	 * @param InParentOpName the name of the op to parent to
	 * @return true if both parent and child were found, and the parent relationship was allowed */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API bool SetParentOpByName(const FName InChildOpName, const FName InParentOpName) const;
	
	/** Get the name of the parent op for the given op.
	 * @param InOpName the name of the op to get the parent of
	 * @return the name of the parent op, or None if the op has no parent. Raises a script error, and returns None, if there is no op with that name. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API FName GetParentOpByName(const FName InOpName) const ;

	/** Get the index of an op.
	 * @param InOpName the name of the op to get the index of
	 * @return the integer index of the op in the stack or -1 if op not found. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API int32 GetIndexOfOpByName(const FName InOpName) const;

	/** Automatically add basic retargeting operations
	 * Adds these ops in the following order: Pelvis Motion, FK Chains, IK Chains, IK Solve and Root Motion
	 * If any of these ops are already present, they will not be re-added.
	 * @param bRunInitialSetup: if true, will run the initial setup routine on each op after they are all added to the stack. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void AddDefaultOps() const;

	/** Force the op to run the initial setup. This is normally run when an Op is added through the editor UI.
	 * NOTE: ops may not have custom initial setup routines; the exact behavior is op-dependent
	 * @param InOpIndex the index of the op to run setup on */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void RunOpInitialSetup(const int32 InOpIndex) const;

	/** Force all ops to use the assigned IK Rig and update their chain mappings.
	 * NOTE: some ops may not reference an IK Rig at all; the exact behavior is op-dependent
	 * Raises a script error, and changes nothing, if the editor's asset reference filter does not let this retargeter reference the IK Rig from
	 * an op that it would change, or, while a filter is bound, if that check would have to run on another thread than the game thread. Ops
	 * that already have the IK Rig, and None, are not checked.
	 * It also raises, and changes nothing, if the IK Rig is not available.
	 * @param InSourceOrTarget whether to assign the provided IK Rig as a source or target IK Rig
	 * @param InIKRig the IK Rig asset to assign */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void AssignIKRigToAllOps(const ERetargetSourceOrTarget InSourceOrTarget, const UIKRigDefinition* InIKRig) const;

	// Tell each op to reset any settings associated with this chain
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API void ResetChainSettingsInAllOps(const FName InTargetChainName) const;

	/** Get the number of Ops in the stack.
	 * @return int, the number of ops */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API int32 GetNumRetargetOps() const;

	/** Move the retarget op at the given index to the target index.
	 * NOTE: due to constraints on execution order, the actual index may differ from what is requested
	 * Raises a script error, returns false and leaves the stack unchanged if either index is outside the stack.
	 * @InOpToMoveIndex the index of the op to be moved
	 * @InTargetIndex the index where the op should be moved to
	 * @return true if the op was moved */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget")
	UE_API bool MoveRetargetOpInStack(int32 InOpToMoveIndex, int32 InTargetIndex) const;

	/** Toggle an op on/off.
	 * @param InRetargetOpIndex the index of the op to modify
	 * @param bIsEnabled if true, turns the op On, else Off
	 * @return true if op was found at index */ 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget")
	UE_API bool SetRetargetOpEnabled(int32 InRetargetOpIndex, bool bIsEnabled) const;

	/** Get enabled status of the given Op.
	 * @param InRetargetOpIndex the index of the op to get the enabled state for
	 * @return true if op is enabled, false if op is disabled or not found */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API bool GetRetargetOpEnabled(int32 InRetargetOpIndex) const;
	
	/** Get a controller to get/set the settings for a given op in the stack
	 * NOTE: the returned UIKRetargetOpControllerBase* should be cast to the type specific to your op to get full functionality for that op.
	 * @param InOpIndex: the index of the op in the stack to return a controller for
	 * @return a pointer to the base op controller UClass or null if the op was not found */
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API UIKRetargetOpControllerBase* GetOpController(int32 InOpIndex);

	/** Get the types of op that can be added to the stack (the ones the editor's add op menu offers), sorted by type.
	 * Each one says which op it must be parented to and whether the stack can hold more than one. Abstract and deprecated op types are not listed.
	 * @return the op types */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FIKRetargetOpTypeInfo> GetRetargetOpTypes() const;

	/** Get the type of the op with the given name, as the full path of its UStruct type (the form AddRetargetOp() takes).
	 * Raises a script error, and returns an empty string, if there is no op with that name.
	 * @param InOpName the name of the op
	 * @return the type of the op */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FString GetOpTypeByName(const FName InOpName) const;

	/** Get the names of the ops that are parented to the op with the given name, in stack order (empty if it has none).
	 * Raises a script error, and returns an empty list, if there is no op with that name.
	 * @param InOpName the name of the parent op
	 * @return the names of its child ops */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FName> GetChildOpsByName(const FName InOpName) const;

	//
	// RETARGET OPS C++ ONLY API
	//
	
	// add a new retarget op to the stack. An op that needs a parent op is refused (returns -1) unless InParentOpName names one of the right type,
	// or, with no name, the stack has an op of that type to parent it to.
	UE_API int32 AddRetargetOp(const UScriptStruct* InRetargetOpType, const FName InParentOpName = NAME_None) const;

	// Gather up all the ops that are children of this op
	UE_API TArray<int32> GetChildOpIndices(const int32 InOpIndex) const;

	// Returns true if this op type can contain child ops (ops forced to be ordered before the parent)
	UE_API bool GetCanOpHaveChildren(const int32 InOpIndex) const;

	// Get the index of the parent op or INDEX_NONE if it's root level
	UE_API int32 GetParentOpIndex(const int32 InOpIndex) const;

	// Return NameToMakeUnique with a numbered suffix that makes it unique in the stack
	UE_API FName GetUniqueOpName(const FName NameToMakeUnique, int32 OpIndexToIgnore) const;

	// Get access to the first retarget operation of the given type
	template <typename T>
	T* GetFirstRetargetOpOfType() const
	{
		return Asset->GetFirstRetargetOpOfType<T>();
	}

	// Get access to the given retarget operation by index.
	UE_API FIKRetargetOpBase* GetRetargetOpByIndex(const int32 InOpIndex) const;

	// Get access to the given retarget operation by name.
	UE_API FIKRetargetOpBase* GetRetargetOpByName(const FName InOpName) const;

	// Get access to the given retarget operation.
	UE_API FInstancedStruct* GetRetargetOpStructAtIndex(int32 Index) const;

	// Get the index of a given retarget operation. 
	UE_API int32 GetIndexOfRetargetOp(FIKRetargetOpBase* RetargetOp) const;

	// A callback whenever the property of an op is modified
	UE_API void OnOpPropertyChanged(const FName& InOpName, const FPropertyChangedEvent& InPropertyChangedEvent) const;

	// Return pointer to the memory associated with the given chain on the given op.
	UE_API uint8* GetChainSettingsMemory(const FName& InOpName, const FName InChainName) const;

	//
	// GENERAL C++ ONLY API
	//
	
	// Ensures all internal data is compatible with assigned meshes and ready to edit.
	// - Removes bones from retarget poses that are no longer in skeleton
	// - Removes chain settings for chains that are no longer in target IK Rig
	UE_API void CleanAsset() const;
	
	// Get either source or target IK Rig 
	UE_API UIKRigDefinition* GetIKRigWriteable(const ERetargetSourceOrTarget SourceOrTarget) const;
	
	// Get if we've already asked to fix the root height for the given skeletal mesh 
	UE_API bool GetAskedToFixRootHeightForMesh(USkeletalMesh* Mesh) const;
	
	// Set if we've asked to fix the root height for the given skeletal mesh 
	UE_API void SetAskedToFixRootHeightForMesh(USkeletalMesh* Mesh, bool InAsked) const;
	
	// Get name of the Root bone used for retargeting. 
	UE_API FName GetPelvisBone(const ERetargetSourceOrTarget SourceOrTarget) const;

	//
	// RETARGET CHAIN MAPPING PUBLIC/SCRIPTING API
	//
	
	/** Use string comparision to find "best" Source chain to map to each Target chain or clear the mappings
	 * Raises a script error and changes nothing if no op in the stack has a chain map (call AddDefaultOps, or add an op that maps chains),
	 * or if InOpName names an op that does not exist or has no chain map.
	 * @param AutoMapType an enum specifying the type of mapping to perform (ie, Exact, Fuzzy or Clear)
	 * @param bForceRemap if false, will only remap those mappings that unset/None
	 * @param InOpName if specified, will auto-map only the chain mapping in the specified op, otherwise applies to all ops*/
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void AutoMapChains(const EAutoMapChainType AutoMapType, const bool bForceRemap, const FName InOpName=NAME_None) const;

	/** Assign a source chain to the given target chain. Animation will be copied from the source to the target.
	 * @param InSourceChainName the name of the source retarget chain to assign
	 * @param InTargetChainName the name of the target chain to map
	 * @param InOpName if specified, will set the source chain only for that op (otherwise applies to all ops with a chain mapping)*/
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API bool SetSourceChain(FName InSourceChainName, FName InTargetChainName, const FName InOpName=NAME_None) const;

	/** Get the name of the source chain mapped to a given target chain (the chain animation is copied FROM).
	 * @param InTargetChainName the name of the target retarget chain to get a mapping for
	 * @param InOpName if specified, will get the source chain for that op (otherwise gets the first chain mapping in the op stack)
	 * @return the name of the source chain mapped to the given target chain (or None if not mapped) */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API FName GetSourceChain(const FName& InTargetChainName, const FName InOpName=NAME_None) const;

	/** Reset the settings for the given chain in the given op back to the defaults.
	 * @param InTargetChainName the name of the chain
	 * @param InOpName the name of the op containing the chain settings */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void ResetChainSettingsToDefault(const FName InTargetChainName, const FName InOpName) const;

	/** Get the target IK Rig associated with the given Op. May be different than the default IK Rig.
	 * NOTE: all ops use the global SOURCE IK rig, but each op may use its own custom TARGET IK Rig.
	 * NOTE: not all ops maintain their own target IK Rig in which case this function returns nullptr
	 * NOTE: some ops may refer to the target IK Rig used by their parent op. In that case, this function returns the parent Op's IK Rig.
	 * @param InOpName the name of the retarget op
	 * @return the IK Rig assset associated with this op */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API const UIKRigDefinition* GetTargetIKRigForOp(const FName InOpName) const;

	/** Get the names of the ops that have a chain map (a mapping from target chains to source chains), in stack order.
	 * @return the names of the ops with a chain map */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FName> GetOpsWithChainMaps() const;

	/** Get the chain map of the given op: each target chain mapped to the source chain it copies animation from (None if it is not mapped),
	 * from the root to the tip of the target IK Rig, as the editor lists them.
	 * Raises a script error, and returns an empty map, if there is no op with that name or it has no chain map, or if InOpName is None and no op has one.
	 * @param InOpName the op to read the chain map of; if None, the first op in the stack that has one
	 * @return the source chain for each target chain */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TMap<FName, FName> GetChainMap(const FName InOpName=NAME_None) const;

	//
	// RETARGET CHAIN MAPPING C++ ONLY API
	//

	/** Get access to the mapping between source/target chains for the particular op (may be null)
	 * If no op name is specified, it returns the first chain mapping it finds*/
	UE_API const FRetargetChainMapping* GetChainMapping(const FName InOpName = NAME_None) const;

	// Clean all chain mappings in all ops, or if InOpName is specified, just that op
	UE_API void CleanChainMaps(const FName InOpName=NAME_None) const;
	
	// Ask if the given op has settings for the given chain that are not at the default
	UE_API bool AreChainSettingsAtDefault(const FName InTargetChainName, const FName InOpName) const;
	
	// Get whether the given chain's IK goal is connected to a solver 
	UE_API bool IsChainGoalConnectedToASolver(const FName& GoalName) const;
	
	// Call this when IK Rig chain is added or removed. 
	UE_API void HandleRetargetChainAdded(UIKRigDefinition* IKRig) const;
	
	// Call this when IK Rig chain is renamed. Retains existing mappings using the new name 
	UE_API void HandleRetargetChainRenamed(UIKRigDefinition* InIKRig, FName OldChainName, FName NewChainName) const;
	
	// Call this when IK Rig chain is removed. 
	UE_API void HandleRetargetChainRemoved(UIKRigDefinition* IKRig, const FName& InChainRemoved) const;

	//
	// RETARGET POSE PUBLIC/SCRIPTING API
	//
	
	/** Add new retarget pose.
	 * @param NewPoseName The name to assign to the new retarget pose
	 * @param SourceOrTarget Specifies whether the pose applies to the source or target skeleton
	 * @return The name of the newly created retarget pose */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API FName CreateRetargetPose(const FName& NewPoseName, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Remove a retarget pose.
	 * @param PoseToRemove The name of the retarget pose to remove
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the pose was found and successfully removed, false otherwise */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API bool RemoveRetargetPose(const FName& PoseToRemove, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Duplicate a retarget pose.
	 * @param PoseToDuplicate The name of the retarget pose to duplicate
	 * @param NewName The name to assign to the duplicated pose
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return The name of the new duplicated pose, or NAME_None if PoseToDuplicate is not found */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API FName DuplicateRetargetPose(const FName PoseToDuplicate, const FName NewName, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Rename current retarget pose.
	 * @param OldPoseName The current name of the retarget pose to rename
	 * @param NewPoseName The new name to assign to the retarget pose
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the pose was found and successfully renamed, false otherwise */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API bool RenameRetargetPose(const FName OldPoseName, const FName NewPoseName, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Change which retarget pose is used by the retargeter at runtime.
	 * @param CurrentPose The name of the retarget pose to set as current
	 * @param SourceOrTarget Specifies whether the pose applies to the source or target skeleton
	 * @return True if the current pose was successfully set, false otherwise */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API bool SetCurrentRetargetPose(FName CurrentPose, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Get the name of the current retarget pose.
	 * @param SourceOrTarget Specifies whether to retrieve the pose from the source or target skeleton
	 * @return The name of the current retarget pose */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API FName GetCurrentRetargetPoseName(const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Get access to array of retarget poses.
	 * In Python (and Blueprint) this returns a copy: changing it does not change the retargeter. Read a pose with
	 * GetRetargetPoseBoneRotationOffsets() and GetRetargetPoseRootOffset(), and change it with SetRetargetPoseBoneRotationOffset() and
	 * SetRetargetPoseRootOffset().
	 * @param SourceOrTarget Specifies whether to retrieve poses from the source or target skeleton
	 * @return The map of retarget pose names to their pose data (a reference in C++) */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API TMap<FName, FIKRetargetPose>& GetRetargetPoses(const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Get the current retarget pose.
	 * Raises a script error if the asset's current pose name no longer matches a pose. The asset is repaired to use the default pose first.
	 * In Python (and Blueprint) this returns a copy: changing it does not change the retargeter. Change the current pose with
	 * SetRotationOffsetForRetargetPoseBone() and SetRootOffsetInRetargetPose(), or any pose with SetRetargetPoseBoneRotationOffset() and
	 * SetRetargetPoseRootOffset().
	 * @param SourceOrTarget Specifies whether to retrieve the pose from the source or target skeleton
	 * @return The current retarget pose data (a reference in C++) */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API FIKRetargetPose& GetCurrentRetargetPose(const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Reset a retarget pose for the specified bones.
	 * @param PoseToReset The name of the retarget pose to reset
	 * @param BonesToReset The array of bone names to reset; if empty, resets all bones to the reference pose
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API void ResetRetargetPose(const FName& PoseToReset, const TArray<FName>& BonesToReset, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Set a delta rotation for a given bone in the current retarget pose.
	 * @param BoneName The name of the bone to apply the rotation offset to
	 * @param RotationOffset The quaternion representing the rotation offset to apply
	 * @param SkeletonMode Specifies whether the bone belongs to the source or target skeleton */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API void SetRotationOffsetForRetargetPoseBone(const FName& BoneName, const FQuat& RotationOffset, const ERetargetSourceOrTarget SkeletonMode) const;

	/** Get a delta rotation for a given bone in the current retarget pose.
	 * @param BoneName The name of the bone to retrieve the rotation offset for
	 * @param SourceOrTarget Specifies whether the bone belongs to the source or target skeleton
	 * @return The quaternion representing the rotation offset for the specified bone */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API FQuat GetRotationOffsetForRetargetPoseBone(const FName& BoneName, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Set the translation offset on the retarget pelvis bone for the current retarget pose.
	 * @param TranslationOffset The vector representing the translation offset to apply to the pelvis bone
	 * @param SourceOrTarget Specifies whether the pelvis bone belongs to the source or target skeleton */
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta =(BlueprintThreadSafe))
	UE_API void SetRootOffsetInRetargetPose(const FVector& TranslationOffset, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Get the translation offset on the retarget pelvis bone for the current retarget pose.
	 * @param SourceOrTarget Specifies whether the pelvis bone belongs to the source or target skeleton
	 * @return The vector representing the translation offset of the pelvis bone */
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API FVector GetRootOffsetInRetargetPose(const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Automatically align all bones in mapped chains and store in the current retarget pose.
	 * Raises a script error, and leaves the current retarget pose unchanged, if the retargeter cannot be initialized with its source and target meshes or has no mapped chains.
	 * @param SourceOrTarget Specifies whether to align bones in the source or target skeleton
	 * @param Method The method to use for automatic alignment (defaults to ChainToChain) */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API void AutoAlignAllBones(ERetargetSourceOrTarget SourceOrTarget, const ERetargetAutoAlignMethod Method = ERetargetAutoAlignMethod::ChainToChain) const;

	/** Automatically align an array of bones and store in the current retarget pose.
	 * @param BonesToAlign The array of bone names to align; bones not in mapped chains are ignored
	 * @param Method The method to use for automatic alignment
	 * @param SourceOrTarget Specifies whether to align bones in the source or target skeleton */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API void AutoAlignBones(const TArray<FName>& BonesToAlign, const ERetargetAutoAlignMethod Method, ERetargetSourceOrTarget SourceOrTarget) const;

	/** Moves the entire skeleton vertically until the specified bone is the same height off the ground as in the reference pose.
	 * Raises a script error, and leaves the current retarget pose unchanged, if the skeleton has no bone with that name.
	 * @param ReferenceBone The name of the bone to use as a reference for ground snapping
	 * @param SourceOrTarget Specifies whether the skeleton belongs to the source or target */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API void SnapBoneToGround(FName ReferenceBone, ERetargetSourceOrTarget SourceOrTarget);

	/** Get all the bone rotation offsets stored in a retarget pose. This reads any pose by name, not only the current one.
	 * A bone that is not in the map has no offset. Use GetRetargetPoses() to list the pose names.
	 * Raises a script error, and returns an empty map, if there is no pose with that name.
	 * @param PoseName The name of the retarget pose to read
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return The local-space rotation offset of each bone that has one */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TMap<FName, FQuat> GetRetargetPoseBoneRotationOffsets(const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Get the translation offset on the retarget pelvis bone stored in a retarget pose. This reads any pose by name, not only the current one.
	 * Raises a script error, and returns a zero vector, if there is no pose with that name.
	 * @param PoseName The name of the retarget pose to read
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return The global-space translation offset of the pelvis bone */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FVector GetRetargetPoseRootOffset(const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Set the rotation offset of a bone in a retarget pose. This changes any pose by name, not only the current one, and can be undone.
	 * Raises a script error, and changes nothing, if there is no pose with that name on that side, BoneName is None, or the side's preview mesh
	 * has no bone with that name.
	 * @param PoseName The name of the retarget pose to change
	 * @param BoneName The name of the bone
	 * @param RotationOffset The local-space rotation offset of the bone (identity for no offset)
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the offset was set */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetRetargetPoseBoneRotationOffset(const FName PoseName, const FName BoneName, const FQuat& RotationOffset, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Set the translation offset on the retarget pelvis bone in a retarget pose. This changes any pose by name, not only the current one, and
	 * can be undone.
	 * Raises a script error, and changes nothing, if there is no pose with that name on that side.
	 * @param PoseName The name of the retarget pose to change
	 * @param TranslationOffset The global-space translation offset of the pelvis bone
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the offset was set */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetRetargetPoseRootOffset(const FName PoseName, const FVector& TranslationOffset, const ERetargetSourceOrTarget SourceOrTarget) const;

	/** Create a retarget pose from a pose in a Pose Asset, the same way the retarget editor's Import Retarget Pose does, and make it the current pose.
	 * Each bone whose rotation differs from the preview mesh's reference pose gets a rotation offset, and the pelvis gets the translation offset.
	 * Raises a script error, and creates nothing, if the Pose Asset is missing, has no pose with that name or uses a skeleton that is not
	 * compatible with the preview mesh's, or if that side has no preview mesh or no IK Rig (which names the pelvis). It also raises, and creates
	 * nothing, if the Pose Asset is not available.
	 * @param PoseAsset The Pose Asset to read the pose from
	 * @param PoseName The name of the pose in the Pose Asset
	 * @param SourceOrTarget Specifies whether to create the pose for the source or target skeleton
	 * @param NewRetargetPoseName The name of the new retarget pose (made unique); if None, the Pose Asset's name, as in the editor
	 * @return The name of the new retarget pose, or None if nothing was imported */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FName ImportRetargetPoseFromPoseAsset(UPoseAsset* PoseAsset, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget, const FName NewRetargetPoseName = NAME_None) const;

	/** Create a retarget pose from a frame of an animation sequence, the same way the retarget editor's Import Retarget Pose from Sequence does,
	 * and make it the current pose. The frame is evaluated on the preview mesh; each bone whose rotation differs from the reference pose gets a
	 * rotation offset, and the pelvis gets the translation offset.
	 * Raises a script error, and creates nothing, if the sequence is missing, has no frames, does not have that frame or uses a skeleton that is
	 * not compatible with the preview mesh's, or if that side has no preview mesh. It also raises, and creates nothing, if the sequence is not
	 * available.
	 * @param Sequence The animation sequence to read the pose from
	 * @param Frame The frame to read, from 0 to the number of frames minus one
	 * @param SourceOrTarget Specifies whether to create the pose for the source or target skeleton
	 * @param NewRetargetPoseName The name of the new retarget pose (made unique); if None, ImportedRetargetPose, as in the editor
	 * @return The name of the new retarget pose, or None if nothing was imported */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FName ImportRetargetPoseFromAnimSequence(UAnimSequence* Sequence, const int32 Frame, const ERetargetSourceOrTarget SourceOrTarget, const FName NewRetargetPoseName = NAME_None) const;

	/** Create a Pose Asset holding a retarget pose, like the retarget editor's Export Retarget Pose. The asset is created in memory and not saved,
	 * as in the editor; save it with the editor asset library. It uses the preview mesh's skeleton and holds one pose with a unique name (read it
	 * with the Pose Asset's get_pose_names). The pose is the preview mesh's reference pose with the retarget pose's offsets applied as the retargeter
	 * applies them, except that bone scales are kept (the retargeter's own pose drops them). ImportRetargetPoseFromPoseAsset gives the same
	 * retarget pose back for offsets of 0.05 degrees or more on the pelvis and the bones below it; an offset on a bone above the pelvis comes back
	 * folded into the pelvis offset.
	 * Raises a script error, and creates nothing, if there is no retarget pose with that name, that side has no preview mesh, the asset path is
	 * not a valid long package path (for example /Game/Poses/PA_RetargetPose), the folder is not writable or not available, or an asset already
	 * exists there.
	 * @param RetargetPoseName The name of the retarget pose to export
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @param AssetPath The long package path of the new Pose Asset, or its virtual path as the Content Browser shows it
	 * @return The new Pose Asset, or None if nothing was exported */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API UPoseAsset* ExportRetargetPoseToPoseAsset(const FName RetargetPoseName, const ERetargetSourceOrTarget SourceOrTarget, const FString& AssetPath) const;

	//
	// RETARGET POSE C++ ONLY API
	//
	
	// Add a numbered suffix to the given pose name to make it unique. 
	UE_API FName MakePoseNameUnique(
		const FString& PoseName,
		const ERetargetSourceOrTarget SourceOrTarget) const;

	TWeakPtr<const FIKRigSkeleton> GetCachedIKRigSkeleton(const USkeletalMesh* InSkeletalMesh) const;

	//
	// RETARGET OVERRIDES PUBLIC/SCRIPTING API
	//

	/** Add a new override set to store retarget op setting overrides.
	* @param InOverrideSetName    The name of the new set.
	* @return The name of the new retarget override set (guaranteed unique). */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API FName AddNewRetargetOverrideSet(FName InOverrideSetName);

	/** Remove an override set by name.
	* @param InOverrideSetName    The name of the override set to remove.
	* @return True if the override set was removed, false otherwise. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API bool RemoveRetargetOverrideSet(FName InOverrideSetName);

	/** Rename an existing override set.
	* @param InOverrideSetName    The name of the override set to rename.
	* @param InNewName            The new name.
	* @return True if the override set was renamed, false otherwise. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API bool RenameRetargetOverrideSet(FName InOverrideSetName, FName InNewName);

	/** Duplicate an existing override set, creating a new set with all the same property overrides.
	* @param InOverrideSetName    The name of the override set to duplicate.
	* @return The name of the new duplicated override set (guaranteed unique). */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API FName DuplicateRetargetOverrideSet(FName InOverrideSetName);

	/** Reorder an override set relative to another set.
	* The dragged set becomes a sibling of the target (same parent) and is placed before or after it.
	* @param InSetToMove      The override set to move.
	* @param InTargetSet      The override set to position relative to.
	* @param bInsertAfter     If true, insert after target. If false, insert before. */
	UE_API void ReorderOverrideSet(FName InSetToMove, FName InTargetSet, bool bInsertAfter);

	/** Assign a parent to the given override set.
	* NOTE: Override sets can be applied hierarchically to make for easy composition of property overrides.
	* @param InOverrideSetName    The name of the override set to re-parent.
	* @param InParentName         The new parent name or NAME_None.
	* @return True if the override set was re-parented, false otherwise. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API bool SetParentOverrideSet(FName InOverrideSetName, FName InParentName);

	/** Get the name of the parent for the given override set.
	* @param InOverrideSetName    The name of the override set.
	* @return The name of the parent override set or NAME_None. */
	UFUNCTION(BlueprintCallable, Category="IK Retarget")
	UE_API FName GetParentOverrideSet(FName InOverrideSetName);

	/** Get the names of all the override sets in the retargeter. Use GetParentOverrideSet() to read how they are nested.
	* @return The names of the override sets. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FName> GetOverrideSetNames() const;

	/** Set the given override set to be active by default (unless otherwise overridden by the user).
	* Raises a script error, and returns false, if there is no override set with that name.
	* @return True if the override set was found and modified, false otherwise. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetOverrideSetActiveByDefault(const FName InOverrideSetName, const bool bActiveByDefault) const;

	/** Get if the given override set is configured to be active by default.
	* Raises a script error, and returns false, if there is no override set with that name.
	* @return True if the override set was found and is active by default, false otherwise. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool GetOverrideSetActiveByDefault(const FName InOverrideSetName) const;

	/** Get the paths of the properties of the given op that can be overridden, in the form AddPropertyOverrideToOp() takes. A path names a setting
	* of the op ("TranslationAlpha"), or a setting inside an array entry ("ChainsToRetarget[2]->RotationAlpha" for one chain of the op).
	* NOTE: a path into an array names the entry by its index, so the override applies to whichever chain is at that index: reordering the chains
	* or assigning a different IK Rig can make it apply to a different chain.
	* Raises a script error, and returns an empty list, if there is no op with that name.
	* @param InOpName The name of the op.
	* @return The property paths that can be overridden. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FString> GetOverridablePropertyPaths(const FName InOpName) const;

	/** Get the names of the ops that have property overrides in the given override set.
	* Raises a script error, and returns an empty list, if there is no override set with that name.
	* @param InOverrideSetName The name of the override set.
	* @return The names of the ops with overrides in the set. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FName> GetOpsWithOverrides(const FName InOverrideSetName) const;

	/** Get the paths of the properties of the given op that are overridden in the given override set (empty if the op has no overrides in it).
	* Raises a script error, and returns an empty list, if there is no override set with that name.
	* @param InOverrideSetName The name of the override set.
	* @param InOpName The name of the op.
	* @return The overridden property paths. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FString> GetPropertyOverridePaths(const FName InOverrideSetName, const FName InOpName) const;

	/** Add a property override for a specific op within a specific override set. The override takes the op's current value for the property;
	* adding an override that already exists sets it to that value again.
	* Raises a script error, and returns false, if there is no override set or op with that name, or the op has no property at that path that can
	* be overridden (see GetOverridablePropertyPaths()). */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool AddPropertyOverrideToOp(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const;

	/** Remove a given property override for a specific op within a specific override set.
	* Raises a script error, and returns false, if there is no override set with that name or it has no override of that property on that op. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool RemovePropertyOverrideFromOp(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const;

	/** Remove all property overrides from all ops stored in the given override set.
	* Raises a script error, and returns false, if there is no override set with that name. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool RemoveAllPropertyOverridesFromSet(const FName InOverrideSetName) const;

	/** Returns true if the given override set has an override for the given property on the given op.
	* Raises a script error, and returns false, if there is no override set with that name. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool HasPropertyOverride(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const;

	/** Get the value of a property override as text, in the form the property's type is written in (for example "0.5", "True" or
	* "(X=0.000000,Y=0.000000,Z=10.000000)"). A curve-bound override uses this value where the curve is missing; a variable-bound override
	* uses the variable instead.
	* Raises a script error, and returns an empty string, if the override set does not exist or has no override of that property on that op.
	* @param InOverrideSetName The name of the override set.
	* @param InOpName The name of the op.
	* @param InPropertyPath The path of the overridden property.
	* @return The value of the override. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FString GetPropertyOverrideValue(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const;

	/** Set the value of a property override from text, in the form GetPropertyOverrideValue() returns.
	* Raises a script error, and changes nothing, if the override set does not exist or has no override of that property on that op, or the text
	* is not a value of the property's type. It also raises, and changes nothing, if the text holds an asset reference (directly, or nested in a
	* struct, array, set or map), other than the one in the same place in the override's value, that the editor's asset reference filter does
	* not let this retargeter reference. A soft reference is judged by its path, without loading the asset, even when no asset is there.
	* It also raises, and changes nothing, if the text names an asset that is not available;
	* the paths in the text are judged before the text is read, so such an asset is not loaded.
	* @param InOverrideSetName The name of the override set.
	* @param InOpName The name of the op.
	* @param InPropertyPath The path of the overridden property.
	* @param InValue The new value as text.
	* @return True if the value was set. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetPropertyOverrideValue(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath, const FString& InValue) const;

	/** Bind a property override to a curve, so that while the retargeter runs the curve's value drives the property. This removes a variable binding.
	* Where the curve is missing, the override's stored value is used (see GetPropertyOverrideValue()).
	* Raises a script error, and returns false, if the override set does not exist or has no override of that property on that op, or the property is
	* not numeric.
	* @param InCurveName The name of the curve to bind. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool BindPropertyOverrideToCurve(
		const FName& InCurveName,
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	/** * Bind the given variable to the given property override. This removes a curve binding.
	* Raises a script error, and returns false, if the override set does not exist or has no override of that property on that op, there is no variable
	* with that name, or the variable's type cannot be bound to the property's type.
	* @param InVariableName The name of the variable to bind. Use NAME_None to unbind.
	* @param InOverrideSetName The name of the override set containing the op.
	* @param InOpName The name of the specific retarget op containing the property.
	* @param InPropertyPath The leaf property path within the op settings.
	* @return true if the binding was successful, false otherwise
	*/
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool BindPropertyOverrideToVariable(
		const FName InVariableName,
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	/** * Clear all bindings on the given property override.
	* Raises a script error, and returns false, if the override set does not exist or has no override of that property on that op.
	* An override that is not bound returns false without raising.
	* @param InOverrideSetName The name of the override set containing the op.
	* @param InOpName The name of the specific retarget op containing the property.
	* @param InPropertyPath The leaf property path within the op settings.
	* @return true if the binding was found and cleared, false otherwise
	*/
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool ClearPropertyOverrideBinding(
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	/** * Get the name of the curve bound to the given property override.
	 * Raises a script error, and returns None, if the override set does not exist or has no override of that property on that op.
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the operation.
	 * @param InPropertyPath The specific property path to check.
	 * @return The name of the bound curve, or NAME_None if it is not bound to a curve.
	 */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FName GetCurveBoundToPropertyOverride(
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	/** * Get the name of the variable bound to the given property override.
	 * Raises a script error, and returns None, if the override set does not exist or has no override of that property on that op.
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the operation.
	 * @param InPropertyPath The specific property path to check.
	 * @return The name of the bound variable, or NAME_None if it is not bound to a variable.
	 */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FName GetVariableBoundToPropertyOverride(
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	//
	// RETARGET OVERRIDES C++ ONLY API
	//
	
	/** Return NameToMakeUnique with a numbered suffix that makes it unique among existing override sets. */
	UE_API FName GetUniqueOverrideSetName(const FName NameToMakeUnique) const;

	/** Get read-only access to all override sets in the retargeter. */
	UE_API const TMap<FName, FRetargetOverrideSet>& GetAllOverrideSets() const;

	/** Get access to an override set by name. */
	UE_API FRetargetOverrideSet* FindOverrideSet(const FName InOverrideSetName) const;

	/** Helper to get a single property override */
	FRetargetOpPropertyOverride* FindPropertyOverride(
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	/** Get a list of all override sets that are children of the given set (recursive). */
	UE_API const TArray<FName> GetAllChildrenOverrideSets(const FName InOverrideSetName) const;

	/** Get a list of all override sets that are direct children of the given set (non-recursive). */
	UE_API const TArray<FName> GetDirectChildrenOverrideSets(const FName InOverrideSetName) const;

	/** Find the specific op overrides within a given override set. */
	UE_API FRetargetOpOverrides* FindOpOverrides(const FName InOverrideSetName, const FName InOpName) const;

	/** Add an Op override entry to the given override set. */
	UE_API FRetargetOpOverrides* AddOpOverrides(const FName InOverrideSetName, const FName InOpName) const;

	/** Remove all property overrides for the given op in the given override set. */
	UE_API bool RemoveOpOverrides(const FName InOverrideSetName, const FName InOpName) const;

	/** Update the value of a stored property override inside the given override set, for the given op and property path. */
	UE_API bool UpdateOverrideValue(
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath,
		const FStructOnScope& InNewValue,
		const bool bShouldTransact=true) const;

	/** Check if this property override is compatible with curve binding (is a numeric type).
	* @param InOpName The name of the specific retarget op containing the property.
	* @param InPropertyPath The leaf property path within the op settings.
	* @return true if the override can be bound to a curve, false otherwise
	*/
	UE_API bool CanPropertyOverrideBindToCurve(
		const FName InOpName,
		const FString& InPropertyPath) const;
	
	/** Add a property override for all properties within the given op. */
	UE_API bool OverrideAllProperties(const FName InOverrideSetName, const FName InOpName) const;

	/** Add a property override for all edited properties within the given op (properties not at their default value). */
	UE_API bool OverrideAllEditedProperties(const FName InOverrideSetName, const FName InOpName) const;

	/** Returns the name of the given override set. */
	UE_API FName GetOverrideSetName(const FRetargetOverrideSet* InOverrideSet) const;

	/** Helper to get an FProperty* for a given property override */
	FProperty* GetPropertyForOverride(const FName InOpName, const FString& InPropertyPath) const;

	//
	// VARIABLES PUBLIC/SCRIPTING API
	//

	/** Get the names of all the variables in this retarget asset.
	 * @return The names of the variables. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API TArray<FName> GetVariableNames() const;

	/** * Adds a new variable to the retargeter's variable container (defaults to float type)
	 * @param InVariableName The desired name for the new variable (if Name_None, a default name is created)
	 * @return The actual name assigned to the variable (may be suffixed if a name collision occurred).
	 */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FName AddNewVariable(const FName InVariableName) const;

	/** * Deletes a variable from the retargeter and clears any associated property bindings.
	 * Raises a script error, and returns false, if there is no variable with that name.
	 * @param InVariableName The name of the variable to remove.
	 * @return True if the variable was found and successfully removed.
	 */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool DeleteVariable(const FName InVariableName) const;

	/** * Renames an existing variable and updates all internal property bindings to reflect the new name.
	 * Invalid characters in the new name are replaced with underscores, as they are when a name is typed in the Variables tab ("My Var" becomes
	 * "My_Var"); use GetVariableNames() to read the result.
	 * Raises a script error, and changes nothing, if there is no variable with that name, or the new name is None, is taken, or only changes the
	 * case of the old one (variable names ignore case).
	 * @param InVariableName The current name of the variable.
	 * @param InNewName The new name to assign to the variable.
	 * @return True if the rename was successful.
	 */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool RenameVariable(const FName InVariableName, const FName InNewName) const;

	/** * Check if a variable with the given name exists in this asset.
	 * @param InVariableName The name to check.
	 * @return True if the variable exists in the property bag.
	 */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool GetVariableExists(const FName InVariableName) const;

	/** Get the type of a variable.
	 * Raises a script error, and returns None, if there is no variable with that name.
	 * @param InVariableName The name of the variable.
	 * @return The type of the variable. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API EPropertyBagPropertyType GetVariableValueType(const FName InVariableName) const;

	/** Get the enum, struct or class that completes the type of a variable whose type is Enum, Struct, Object, SoftObject, Class or SoftClass
	 * (null for the other types).
	 * Raises a script error, and returns null, if there is no variable with that name.
	 * @param InVariableName The name of the variable.
	 * @return The enum, struct or class of the variable's type. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API UObject* GetVariableValueTypeObject(const FName InVariableName) const;

	/** Change the type of a variable, as picking a type in the Variables tab does. Bindings to properties of a type the variable can no longer bind to
	 * are removed.
	 * Raises a script error, and changes nothing, if there is no variable with that name, InValueType is None, or InValueTypeObject does not suit the
	 * type: Enum takes an enum, Struct a struct, Object, SoftObject, Class and SoftClass a class, and the other types take none. It also raises,
	 * and changes nothing, if the editor's asset reference filter does not let this retargeter reference InValueTypeObject; the type object the
	 * variable already has is not checked again. It raises too, and changes nothing, if InValueTypeObject is an asset (a user defined enum or
	 * struct, or a Blueprint class) that is not available.
	 * @param InVariableName The name of the variable.
	 * @param InValueType The new type.
	 * @param InValueTypeObject The enum, struct or class that completes the type, if it needs one.
	 * @return True if the type was changed. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetVariableValueType(const FName InVariableName, const EPropertyBagPropertyType InValueType, UObject* InValueTypeObject = nullptr) const;

	/** Make a variable hold one value, an array, a set or a map of values of its type, as the container picker in the Variables tab does. The
	 * variable keeps its value type; a map's values are of that type, and its keys of InMapKeyType. Bindings to properties of a type the variable
	 * can no longer bind to are removed. SetVariableValueType() makes the variable hold one value again, so set the value type first.
	 * Raises a script error, and changes nothing, if there is no variable with that name, InContainerType is not a container type, a set's value
	 * type or a map's key type cannot be hashed (Bool, Text, and structs without a hash), InMapKeyType is not a type, InMapKeyTypeObject does not
	 * suit InMapKeyType (as for SetVariableValueType()), or InMapKeyTypeObject is given for a container that is not a map. It also raises, and
	 * changes nothing, if InMapKeyTypeObject is not available, or the editor's asset reference filter does not
	 * let this retargeter reference it.
	 * @param InVariableName The name of the variable.
	 * @param InContainerType None for one value, Array, Set or Map.
	 * @param InMapKeyType The type of a map's keys (Name unless given). Only a map has keys, so the other containers do not use it.
	 * @param InMapKeyTypeObject The enum, struct or class that completes a map's key type, if it needs one.
	 * @return True if the variable holds the container. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetVariableContainerType(
		const FName InVariableName,
		const EPropertyBagContainerType InContainerType,
		const EPropertyBagPropertyType InMapKeyType = EPropertyBagPropertyType::Name,
		UObject* InMapKeyTypeObject = nullptr) const;

	/** Get the default value of a variable as text, in the form its type is written in (for example "0.500000" or "True").
	 * Raises a script error, and returns an empty string, if there is no variable with that name.
	 * @param InVariableName The name of the variable.
	 * @return The default value. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API FString GetVariableDefaultValue(const FName InVariableName) const;

	/** Set the default value of a variable from text, in the form GetVariableDefaultValue() returns.
	 * Raises a script error, and changes nothing, if there is no variable with that name or the text is not a value of the variable's type.
	 * It also raises, and changes nothing, if the text holds an asset reference (directly, or nested in a struct, array, set or map), other than
	 * the one in the same place in the variable's value, that the editor's asset reference filter does not let this retargeter reference. A soft
	 * reference is judged by its path, without loading the asset, even when no asset is there.
	 * It also raises, and changes nothing, if the text names an asset that is not available;
	 * the paths in the text are judged before the text is read, so such an asset is not loaded.
	 * @param InVariableName The name of the variable.
	 * @param InValue The new default value as text.
	 * @return True if the value was set. */
	UFUNCTION(meta = (PythonCallable), Category="IK Retarget")
	UE_API bool SetVariableDefaultValue(const FName InVariableName, const FString& InValue) const;

	//
	// VARIABLES C++ ONLY API
	//
	
	/** Get read-only access to the set of variables for this retarget asset. */
	UE_API const FRetargetVariableContainer& GetVariables() const;

	/** * Get the FProperty of a variable by name. 
	 * @param InVariableName The name of the variable to find in the property bag.
	 * @return The FProperty if found, otherwise nullptr.
	 */
	UE_API const FProperty* GetVariableProperty(const FName InVariableName) const;

	/** * Determine if the source property (override) can be bound to the target (variable). 
	 * This checks for type compatibility, including allowed casts like float to double.
	 * @param Source The property override being bound. 
	 * @param Target The property of the variable being bound to.
	 * @return True if the properties are compatible for a data binding.
	 */
	UE_API static bool IsPropertyCompatibleForBinding(const FProperty* Source, const FProperty* Target);

	/** Get if the property override is bound to anything (curve or variable).
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the operation.
	 * @param InPropertyPath The specific property path to check.
	 * @return true if the override is bound to anything, false otherwise
	 */
	UE_API bool GetPropertyOverrideHasBinding(
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath) const;

	/** * Changes the underlying data type of a variable. This may clear existing bindings if types become incompatible.
	 * @param InVariableName The name of the variable to modify.
	 * @param NewPinType The new type definition (float, bool, etc.) via a Graph Pin Type.
	 * @return True if the type was successfully changed.
	 */
	UE_API bool SetVariableType(const FName InVariableName, const FEdGraphPinType& NewPinType) const;

	/** * Helper to iterate every PropertyOverride in the asset.
	 * @param Visitor A lambda or function to execute for every override found in the asset.
	 */
	void IterateAllOverrides(const TFunctionRef<void(FRetargetOpPropertyOverride&)>& Visitor) const;

private:

	/** Controller functions call this anytime the override sets are modified */
	void PostEditOverrideSets() const;

	/** Gives a variable a new property description (its type), and removes the bindings it can no longer serve. Used by both ways of setting the type. */
	bool ApplyVariablePropertyDesc(const FName InVariableName, const FPropertyBagPropertyDesc& InNewDesc) const;
	
	// Remove bones from retarget poses that are no longer in skeleton 
	UE_API void CleanPoseList(const ERetargetSourceOrTarget SourceOrTarget) const;
	
	//
	// BEGIN DEPRECATED PUBLIC API
	//
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
public:

	// get access to the mapping between source/target chains
	UE_DEPRECATED(5.6, "Chain mappings are stored on individual ops. Use the version that takes an op name. ")
	const FRetargetChainMapping& GetChainMapping() const;
	
	UE_DEPRECATED(5.6, "Root settings are now accessed through the Pelvis Motion Op controller.")
	// Deprecated: raises a script error and returns the legacy root settings, which have no effect on the retargeter.
	// Use the Pelvis Motion op controller instead: GetOpController(OpIndex), then GetSettings().
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API FTargetRootSettings GetRootSettings() const;

	UE_DEPRECATED(5.6, "Root settings are now accessed through the Pelvis Motion Op controller.")
	// Deprecated: raises a script error and changes nothing.
	// Use the Pelvis Motion op controller instead: GetOpController(OpIndex), then SetSettings(Settings).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void SetRootSettings(const FTargetRootSettings& RootSettings) const;

	UE_DEPRECATED(5.6, "Global settings are now accessed through Op controllers that perform the same duties.")
	// Deprecated: raises a script error and returns the legacy global settings, which have no effect on the retargeter.
	// Use the controllers of the ops that replaced them instead: GetOpController(OpIndex), and SetRetargetOpEnabled(OpIndex, bIsEnabled).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API FRetargetGlobalSettings GetGlobalSettings() const;

	UE_DEPRECATED(5.6, "Global settings are now accessed through Op controllers that perform the same duties.")
	// Deprecated: raises a script error and changes nothing.
	// Use the controllers of the ops that replaced them instead: GetOpController(OpIndex), and SetRetargetOpEnabled(OpIndex, bIsEnabled).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API void SetGlobalSettings(const FRetargetGlobalSettings& GlobalSettings) const;

	UE_DEPRECATED(5.6, "Access to chain settings must go through an Op controller now.")
	// Deprecated: raises a script error and returns the legacy chain settings, which have no effect on the retargeter.
	// Use the controller of the op that works on the chain instead: GetOpController(OpIndex).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API FTargetChainSettings GetRetargetChainSettings(const FName& TargetChainName) const;

	UE_DEPRECATED(5.6, "Access to chain settings must go through an Op controller now.")
	// Deprecated: raises a script error, changes nothing and returns false.
	// Use the controller of the op that works on the chain instead: GetOpController(OpIndex).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API bool SetRetargetChainSettings(const FName& TargetChainName, const FTargetChainSettings& Settings) const;

	UE_DEPRECATED(5.6, "Access to chain settings must go through an Op controller now.")
	// Deprecated: raises a script error and returns the legacy chain settings, which have no effect on the retargeter.
	// Use the controller of the op that works on the chain instead: GetOpController(OpIndex).
	UFUNCTION(BlueprintCallable, Category="IK Retarget", meta = (BlueprintThreadSafe))
	UE_API const TArray<URetargetChainSettings*>& GetAllChainSettings() const;

	// convenience to get chain settings UObject by name
	UE_DEPRECATED(5.6, "Access to chain settings must go through an Op controller now.")
	UE_API URetargetChainSettings* GetChainSettings(const FName& TargetChainName) const;

	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	//
	// END DEPRECATED PUBLIC API
	//
	
private:

	//
	// DELEGATE CALLBACKS FOR OUTSIDE SYSTEMS
	//
	DECLARE_MULTICAST_DELEGATE(FOnRetargeterNeedsInitialized);
	FOnRetargeterNeedsInitialized RetargeterNeedsInitialized;

	DECLARE_MULTICAST_DELEGATE(FOnOpStackModified);
	FOnOpStackModified OpStackModified;

	DECLARE_MULTICAST_DELEGATE(FOnOverrideSetsModified);
	FOnOverrideSetsModified OverrideSetsModified;

	DECLARE_MULTICAST_DELEGATE(FOnVariablesModified);
	FOnVariablesModified VariablesModified;
	
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnIKRigReplaced, ERetargetSourceOrTarget);
	FOnIKRigReplaced IKRigReplaced;
	
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnPreviewMeshReplaced, ERetargetSourceOrTarget);
	FOnPreviewMeshReplaced PreviewMeshReplaced;

	// auto pose generator
	TUniquePtr<FRetargetAutoPoseGenerator> AutoPoseGenerator;

	// only allow modifications to data model from one thread at a time
	mutable FCriticalSection ControllerLock;

	// prevent reinitializing from inner operations
	mutable int32 ReinitializeScopeCounter = 0;

private:
	// a dummy UObject to wrap UStructs for the details panel
	// maps each mode to its corresponding UIKRigStructViewer wrapper
	UPROPERTY(Transient)
	TMap<ERetargetStructViewerMode, TObjectPtr<UIKRigStructViewer>> StructViewers;

	// transient cache used for duration of editing
	mutable TMap<const USkeletalMesh*, TSharedPtr<FIKRigSkeleton>> CachedSkeletons;
	
public:

	// Attach a delegate to be notified whenever either the source or target Preview Mesh asset's are swapped out.
	FOnPreviewMeshReplaced& OnPreviewMeshReplaced(){ return PreviewMeshReplaced; };
	
	// Attach a delegate to be notified whenever either the source or target IK Rig asset's are swapped out.
	FOnIKRigReplaced& OnIKRigReplaced(){ return IKRigReplaced; };
	
	// Attach a delegate to be notified whenever the retargeter is modified in such a way that would require re-initialization of the processor.
	FOnRetargeterNeedsInitialized& OnRetargeterNeedsInitialized(){ return RetargeterNeedsInitialized; };

	// Attach a delegate to be notified whenever the op stack is modified.
	FOnOpStackModified& OnOpStackModified(){ return OpStackModified; };

	// Attach a delegate to be notified whenever the override sets are modified.
	FOnOverrideSetsModified& OnOverrideSetsModified(){ return OverrideSetsModified; };

	// Attach a delegate to be notified whenever the variables are modified.
	FOnVariablesModified& OnVariablesModified(){ return VariablesModified; };

	// get the singleton struct viewer for editing structs belonging to the asset this controller controls
	// NOTE: there are 2 details views in the retarget editor, the InMode specifies which viewer you want to reset and reuse
	UE_API UIKRigStructViewer* GetStructViewer(ERetargetStructViewerMode InMode);
	
	friend class UIKRetargeter;
	friend struct FScopedReinitializeIKRetargeter;
};

/** Retargeter can reinit just the processor or other UI as well depending on the data model modification type */
enum class ERetargetRefreshMode : uint8
{
	ProcessorOnly,
	ProcessorAndOpStack,
	ProcessorAndFullUI
};

struct FScopedReinitializeIKRetargeter
{
	FScopedReinitializeIKRetargeter(const UIKRetargeterController *InController, ERetargetRefreshMode InRefreshMode = ERetargetRefreshMode::ProcessorOnly)
	{
		InController->ReinitializeScopeCounter++;
		Controller = InController;
		RefreshMode = InRefreshMode;
	}
	~FScopedReinitializeIKRetargeter()
	{
		if (--Controller->ReinitializeScopeCounter == 0)
		{
			// processors re-initialize when the asset's version changes; an open retarget editor bumps it too, but a script edit with no editor
			// open has only this, so without it every processor that already ran (the auto-align helper, anim nodes in the level) keeps the old setup
			if (Controller->Asset)
			{
				Controller->Asset->IncrementVersion();
			}
			Controller->RetargeterNeedsInitialized.Broadcast();

			if (RefreshMode == ERetargetRefreshMode::ProcessorAndOpStack)
			{
				Controller->OpStackModified.Broadcast();
			}
		}
	};

	const UIKRetargeterController* Controller;
	ERetargetRefreshMode RefreshMode = ERetargetRefreshMode::ProcessorOnly;
};

#undef UE_API
