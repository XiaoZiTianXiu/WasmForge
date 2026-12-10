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

#include "IKRetargeterToolset.generated.h"

/**
 * AI tools that edit and inspect IK Retargeter assets: IK Rigs and preview meshes, the op stack, chain mapping, retarget poses, override sets
 * and variables. Each tool takes the retargeter and does what the IK Retargeter controller function of the same name does (see
 * UIKRetargeterController). A tool raises a script error, and changes nothing, if the retargeter is missing, cannot be read, or (for an
 * edit) cannot be changed.
 * Generated from the script API by the IK Rig toolset generator; keep in step with the controllers.
 */
UCLASS(MinimalAPI)
class UIKRetargeterToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Set the IK Rig to use as the source or target (to copy animation FROM/TO)
	 * The ops that use their own target IK Rig keep it. In the editor, setting the IK Rig asks whether to assign it to all ops; a call from a script
	 * does not ask, so call AssignIKRigToAllOps to do that.
	 * Raises a script error, and changes nothing, if the editor's asset reference filter does not let this retargeter reference the IK Rig (the
	 * asset pickers in the editor would not offer it). Passing None, or the IK Rig the retargeter already has, is always allowed. The filter can
	 * only be asked on the game thread, so called on another thread while a filter is bound, it raises and changes nothing.
	 * The IK Rig's preview mesh is copied to the retargeter, unless the filter does not let the retargeter reference the mesh: then the IK Rig is
	 * still set, the retargeter keeps showing the preview mesh it showed (storing it as its own preview mesh if it came from the previous IK
	 * Rig), and a warning naming the mesh and the reason is logged (no script error is raised). If it showed none, no preview mesh is set.
	 * Raises a script error, and changes nothing, if the IK Rig or its preview mesh is not available.
	 * @param Retargeter the IK Retargeter to change
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @param the IK Rig asset to apply as either the "Source" (to copy FROM) or "Target" (to copy TO) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetIKRig(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget, UIKRigDefinition* IKRig);

	/**
	 * Get either source or target IK Rig
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @return the IK Rig asset associated with either the Source or Target of the IK Retargeter */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static const UIKRigDefinition* GetIKRig(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get all target IK Rigs referenced by all ops
	 * @param Retargeter the IK Retargeter to read
	 * @return an array of all target IK Rig assets associated with all the ops in the stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<UIKRigDefinition*> GetAllTargetIKRigs(UIKRetargeter* Retargeter);

	/**
	 * Set the preview skeletal mesh for either source or target
	 * Raises a script error, and changes nothing, if the editor's asset reference filter does not let this retargeter reference the mesh (the
	 * asset pickers in the editor would not offer it), or, while a filter is bound, if called on another thread than the game thread.
	 * Passing None, or the preview mesh the retargeter already stores, is always allowed.
	 * It also raises, and changes nothing, if the mesh is not available.
	 * @param Retargeter the IK Retargeter to change
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @param InPreviewMesh a skeletal mesh asset to use as the preview mesh in the retarget editor (may be used on other meshes at runtime) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPreviewMesh(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget, USkeletalMesh* InPreviewMesh);

	/**
	 * Get the preview skeletal mesh
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceOrTarget an enum specifying either "Source" or "Target"
	 * @return the skeletal mesh asset currently being used as a preview mesh */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static USkeletalMesh* GetPreviewMesh(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Check whether the retargeter can retarget between two skeletal meshes, and if not why, by setting it up the way the IK Retarget editor,
	 * the animation nodes and the batch retarget do. The report has the errors and warnings that setup logs (the ones the IK Retarget editor
	 * shows in its output log), the enabled ops that could not be set up, and whether any enabled op is ready to run. An op whose type no longer
	 * exists, or an IK Rig that a Run IK Rig op runs with a solver whose type no longer exists, is an error, and the retargeter is not
	 * set up while there is one. It checks the asset's
	 * own settings: override sets that a caller applies at runtime are not taken into account. Problems with the retargeter are returned in
	 * the report and raise no script error. The asset is not changed.
	 * It raises a script error, and returns a report that is not ready and has the reason as its error, if an asset the check would read is not
	 * available: the meshes, the retargeter's IK Rigs and their preview meshes, or the IK Rig of an op.
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceMesh the mesh to retarget from; if null, the source preview mesh (see GetPreviewMesh())
	 * @param TargetMesh the mesh to retarget to; if null, the target preview mesh (see GetPreviewMesh())
	 * @return what the check found */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargeterValidationReport ValidateRetargeter(UIKRetargeter* Retargeter, USkeletalMesh* SourceMesh = nullptr, USkeletalMesh* TargetMesh = nullptr);

	/**
	 * Add a new retarget op of the given type to the bottom of the stack. Returns the stack index, or -1 if the op was not added.
	 * A type that is not found, is not a retarget op, or is abstract also raises a script error.
	 * So does an op that runs under a parent op (ie Retarget IK Goals under Run IK Rig) when the stack has no op of that parent type: add the parent op first.
	 * So does a second op of a type the stack holds only one of (a singleton, such as Remap Curves), with an error that says so.
	 * @param Retargeter the IK Retargeter to change
	 * @param InIKRetargetOpType: the full package path of the UStruct type, ie /Script/IKRig.IKRetargetPinBoneOp */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static int32 AddRetargetOp(UIKRetargeter* Retargeter, const FString InIKRetargetOpType);

	/**
	 * Remove the retarget op at the given stack index
	 * NOTE: if this op is a parent, all it's children will be removed as well
	 * @param Retargeter the IK Retargeter to change
	 * @param InOpIndex: the index of the op to remove
	 * @return true if op was found and removed, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveRetargetOp(UIKRetargeter* Retargeter, const int32 InOpIndex);

	/**
	 * Remove all ops in the stack.
	 * @param Retargeter the IK Retargeter to change
	 * @return true if any ops were removed, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveAllOps(UIKRetargeter* Retargeter);

	/**
	 * Set the name of the op at the given index in the stack.
	 * @param Retargeter the IK Retargeter to change
	 * @param InName the new name to use
	 * @param InOpIndex the index of the op to be renamed
	 * @return the new name of the op (after it's made unique) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName SetOpName(UIKRetargeter* Retargeter, const FName InName, const int32 InOpIndex);

	/**
	 * Get the name of the op at the given index in the stack.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpIndex the index of the op to get the name of
	 * @return the name of the op. Raises a script error, and returns None, if there is no op at the index. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetOpName(UIKRetargeter* Retargeter, const int32 InOpIndex);

	/**
	 * Set the name of the op to parent this op to
	 * Children ops are forced to execute before their parent
	 * @param Retargeter the IK Retargeter to change
	 * @param InChildOpName the op to be parented
	 * @param InParentOpName the name of the op to parent to
	 * @return true if both parent and child were found, and the parent relationship was allowed */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetParentOpByName(UIKRetargeter* Retargeter, const FName InChildOpName, const FName InParentOpName);

	/**
	 * Get the name of the parent op for the given op.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName the name of the op to get the parent of
	 * @return the name of the parent op, or None if the op has no parent. Raises a script error, and returns None, if there is no op with that name. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetParentOpByName(UIKRetargeter* Retargeter, const FName InOpName);

	/**
	 * Get the index of an op.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName the name of the op to get the index of
	 * @return the integer index of the op in the stack or -1 if op not found. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static int32 GetIndexOfOpByName(UIKRetargeter* Retargeter, const FName InOpName);

	/**
	 * Automatically add basic retargeting operations
	 * Adds these ops in the following order: Pelvis Motion, FK Chains, IK Chains, IK Solve and Root Motion
	 * If any of these ops are already present, they will not be re-added.
	 * @param Retargeter the IK Retargeter to change
	 * @param bRunInitialSetup: if true, will run the initial setup routine on each op after they are all added to the stack. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AddDefaultOps(UIKRetargeter* Retargeter);

	/**
	 * Force the op to run the initial setup. This is normally run when an Op is added through the editor UI.
	 * NOTE: ops may not have custom initial setup routines; the exact behavior is op-dependent
	 * @param Retargeter the IK Retargeter to change
	 * @param InOpIndex the index of the op to run setup on */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void RunOpInitialSetup(UIKRetargeter* Retargeter, const int32 InOpIndex);

	/**
	 * Force all ops to use the assigned IK Rig and update their chain mappings.
	 * NOTE: some ops may not reference an IK Rig at all; the exact behavior is op-dependent
	 * Raises a script error, and changes nothing, if the editor's asset reference filter does not let this retargeter reference the IK Rig from
	 * an op that it would change, or, while a filter is bound, if that check would have to run on another thread than the game thread. Ops
	 * that already have the IK Rig, and None, are not checked.
	 * It also raises, and changes nothing, if the IK Rig is not available.
	 * @param Retargeter the IK Retargeter to change
	 * @param InSourceOrTarget whether to assign the provided IK Rig as a source or target IK Rig
	 * @param InIKRig the IK Rig asset to assign */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AssignIKRigToAllOps(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget InSourceOrTarget, const UIKRigDefinition* InIKRig);

	/**
	 * Tell each op to reset any settings associated with this chain
	 * @param Retargeter the IK Retargeter to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ResetChainSettingsInAllOps(UIKRetargeter* Retargeter, const FName InTargetChainName);

	/**
	 * Get the number of Ops in the stack.
	 * @param Retargeter the IK Retargeter to read
	 * @return int, the number of ops */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static int32 GetNumRetargetOps(UIKRetargeter* Retargeter);

	/**
	 * Move the retarget op at the given index to the target index.
	 * NOTE: due to constraints on execution order, the actual index may differ from what is requested
	 * Raises a script error, returns false and leaves the stack unchanged if either index is outside the stack.
	 * @param Retargeter the IK Retargeter to change
	 * @InOpToMoveIndex the index of the op to be moved
	 * @InTargetIndex the index where the op should be moved to
	 * @return true if the op was moved */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool MoveRetargetOpInStack(UIKRetargeter* Retargeter, int32 InOpToMoveIndex, int32 InTargetIndex);

	/**
	 * Toggle an op on/off.
	 * @param Retargeter the IK Retargeter to change
	 * @param InRetargetOpIndex the index of the op to modify
	 * @param bIsEnabled if true, turns the op On, else Off
	 * @return true if op was found at index */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetOpEnabled(UIKRetargeter* Retargeter, int32 InRetargetOpIndex, bool bIsEnabled);

	/**
	 * Get enabled status of the given Op.
	 * @param Retargeter the IK Retargeter to read
	 * @param InRetargetOpIndex the index of the op to get the enabled state for
	 * @return true if op is enabled, false if op is disabled or not found */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool GetRetargetOpEnabled(UIKRetargeter* Retargeter, int32 InRetargetOpIndex);

	/**
	 * Get the types of op that can be added to the stack (the ones the editor's add op menu offers), sorted by type.
	 * Each one says which op it must be parented to and whether the stack can hold more than one. Abstract and deprecated op types are not listed.
	 * @param Retargeter the IK Retargeter to read
	 * @return the op types */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FIKRetargetOpTypeInfo> GetRetargetOpTypes(UIKRetargeter* Retargeter);

	/**
	 * Get the type of the op with the given name, as the full path of its UStruct type (the form AddRetargetOp() takes).
	 * Raises a script error, and returns an empty string, if there is no op with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName the name of the op
	 * @return the type of the op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FString GetOpTypeByName(UIKRetargeter* Retargeter, const FName InOpName);

	/**
	 * Get the names of the ops that are parented to the op with the given name, in stack order (empty if it has none).
	 * Raises a script error, and returns an empty list, if there is no op with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName the name of the parent op
	 * @return the names of its child ops */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetChildOpsByName(UIKRetargeter* Retargeter, const FName InOpName);

	/**
	 * Use string comparision to find "best" Source chain to map to each Target chain or clear the mappings
	 * Raises a script error and changes nothing if no op in the stack has a chain map (call AddDefaultOps, or add an op that maps chains),
	 * or if InOpName names an op that does not exist or has no chain map.
	 * @param Retargeter the IK Retargeter to change
	 * @param AutoMapType an enum specifying the type of mapping to perform (ie, Exact, Fuzzy or Clear)
	 * @param bForceRemap if false, will only remap those mappings that unset/None
	 * @param InOpName if specified, will auto-map only the chain mapping in the specified op, otherwise applies to all ops */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AutoMapChains(UIKRetargeter* Retargeter, const EAutoMapChainType AutoMapType, const bool bForceRemap, const FName InOpName = NAME_None);

	/**
	 * Assign a source chain to the given target chain. Animation will be copied from the source to the target.
	 * @param Retargeter the IK Retargeter to change
	 * @param InSourceChainName the name of the source retarget chain to assign
	 * @param InTargetChainName the name of the target chain to map
	 * @param InOpName if specified, will set the source chain only for that op (otherwise applies to all ops with a chain mapping) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetSourceChain(UIKRetargeter* Retargeter, FName InSourceChainName, FName InTargetChainName, const FName InOpName = NAME_None);

	/**
	 * Get the name of the source chain mapped to a given target chain (the chain animation is copied FROM).
	 * @param Retargeter the IK Retargeter to read
	 * @param InTargetChainName the name of the target retarget chain to get a mapping for
	 * @param InOpName if specified, will get the source chain for that op (otherwise gets the first chain mapping in the op stack)
	 * @return the name of the source chain mapped to the given target chain (or None if not mapped) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetSourceChain(UIKRetargeter* Retargeter, const FName& InTargetChainName, const FName InOpName = NAME_None);

	/**
	 * Reset the settings for the given chain in the given op back to the defaults.
	 * @param Retargeter the IK Retargeter to change
	 * @param InTargetChainName the name of the chain
	 * @param InOpName the name of the op containing the chain settings */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ResetChainSettingsToDefault(UIKRetargeter* Retargeter, const FName InTargetChainName, const FName InOpName);

	/**
	 * Get the target IK Rig associated with the given Op. May be different than the default IK Rig.
	 * NOTE: all ops use the global SOURCE IK rig, but each op may use its own custom TARGET IK Rig.
	 * NOTE: not all ops maintain their own target IK Rig in which case this function returns nullptr
	 * NOTE: some ops may refer to the target IK Rig used by their parent op. In that case, this function returns the parent Op's IK Rig.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName the name of the retarget op
	 * @return the IK Rig assset associated with this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static const UIKRigDefinition* GetTargetIKRigForOp(UIKRetargeter* Retargeter, const FName InOpName);

	/**
	 * Get the names of the ops that have a chain map (a mapping from target chains to source chains), in stack order.
	 * @param Retargeter the IK Retargeter to read
	 * @return the names of the ops with a chain map */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetOpsWithChainMaps(UIKRetargeter* Retargeter);

	/**
	 * Get the chain map of the given op: each target chain mapped to the source chain it copies animation from (None if it is not mapped),
	 * from the root to the tip of the target IK Rig, as the editor lists them.
	 * Raises a script error, and returns an empty map, if there is no op with that name or it has no chain map, or if InOpName is None and no op has one.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName the op to read the chain map of; if None, the first op in the stack that has one
	 * @return the source chain for each target chain */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TMap<FName, FName> GetChainMap(UIKRetargeter* Retargeter, const FName InOpName = NAME_None);

	/**
	 * Add new retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param NewPoseName The name to assign to the new retarget pose
	 * @param SourceOrTarget Specifies whether the pose applies to the source or target skeleton
	 * @return The name of the newly created retarget pose */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName CreateRetargetPose(UIKRetargeter* Retargeter, const FName& NewPoseName, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Remove a retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param PoseToRemove The name of the retarget pose to remove
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the pose was found and successfully removed, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveRetargetPose(UIKRetargeter* Retargeter, const FName& PoseToRemove, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Duplicate a retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param PoseToDuplicate The name of the retarget pose to duplicate
	 * @param NewName The name to assign to the duplicated pose
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return The name of the new duplicated pose, or NAME_None if PoseToDuplicate is not found */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName DuplicateRetargetPose(UIKRetargeter* Retargeter, const FName PoseToDuplicate, const FName NewName, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Rename current retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param OldPoseName The current name of the retarget pose to rename
	 * @param NewPoseName The new name to assign to the retarget pose
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the pose was found and successfully renamed, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RenameRetargetPose(UIKRetargeter* Retargeter, const FName OldPoseName, const FName NewPoseName, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Change which retarget pose is used by the retargeter at runtime.
	 * @param Retargeter the IK Retargeter to change
	 * @param CurrentPose The name of the retarget pose to set as current
	 * @param SourceOrTarget Specifies whether the pose applies to the source or target skeleton
	 * @return True if the current pose was successfully set, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetCurrentRetargetPose(UIKRetargeter* Retargeter, FName CurrentPose, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get the name of the current retarget pose.
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceOrTarget Specifies whether to retrieve the pose from the source or target skeleton
	 * @return The name of the current retarget pose */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetCurrentRetargetPoseName(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get access to array of retarget poses.
	 * In Python (and Blueprint) this returns a copy: changing it does not change the retargeter. Read a pose with
	 * GetRetargetPoseBoneRotationOffsets() and GetRetargetPoseRootOffset(), and change it with SetRetargetPoseBoneRotationOffset() and
	 * SetRetargetPoseRootOffset().
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceOrTarget Specifies whether to retrieve poses from the source or target skeleton
	 * @return The map of retarget pose names to their pose data (a reference in C++) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TMap<FName, FIKRetargetPose> GetRetargetPoses(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get the current retarget pose.
	 * Raises a script error if the asset's current pose name no longer matches a pose. The asset is repaired to use the default pose first.
	 * In Python (and Blueprint) this returns a copy: changing it does not change the retargeter. Change the current pose with
	 * SetRotationOffsetForRetargetPoseBone() and SetRootOffsetInRetargetPose(), or any pose with SetRetargetPoseBoneRotationOffset() and
	 * SetRetargetPoseRootOffset().
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceOrTarget Specifies whether to retrieve the pose from the source or target skeleton
	 * @return The current retarget pose data (a reference in C++) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetPose GetCurrentRetargetPose(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Reset a retarget pose for the specified bones.
	 * @param Retargeter the IK Retargeter to change
	 * @param PoseToReset The name of the retarget pose to reset
	 * @param BonesToReset The array of bone names to reset; if empty, resets all bones to the reference pose
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ResetRetargetPose(UIKRetargeter* Retargeter, const FName& PoseToReset, const TArray<FName>& BonesToReset, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Set a delta rotation for a given bone in the current retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param BoneName The name of the bone to apply the rotation offset to
	 * @param RotationOffset The quaternion representing the rotation offset to apply
	 * @param SkeletonMode Specifies whether the bone belongs to the source or target skeleton */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRotationOffsetForRetargetPoseBone(UIKRetargeter* Retargeter, const FName& BoneName, const FQuat& RotationOffset, const ERetargetSourceOrTarget SkeletonMode);

	/**
	 * Get a delta rotation for a given bone in the current retarget pose.
	 * @param Retargeter the IK Retargeter to read
	 * @param BoneName The name of the bone to retrieve the rotation offset for
	 * @param SourceOrTarget Specifies whether the bone belongs to the source or target skeleton
	 * @return The quaternion representing the rotation offset for the specified bone */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FQuat GetRotationOffsetForRetargetPoseBone(UIKRetargeter* Retargeter, const FName& BoneName, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Set the translation offset on the retarget pelvis bone for the current retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param TranslationOffset The vector representing the translation offset to apply to the pelvis bone
	 * @param SourceOrTarget Specifies whether the pelvis bone belongs to the source or target skeleton */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRootOffsetInRetargetPose(UIKRetargeter* Retargeter, const FVector& TranslationOffset, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get the translation offset on the retarget pelvis bone for the current retarget pose.
	 * @param Retargeter the IK Retargeter to read
	 * @param SourceOrTarget Specifies whether the pelvis bone belongs to the source or target skeleton
	 * @return The vector representing the translation offset of the pelvis bone */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FVector GetRootOffsetInRetargetPose(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Automatically align all bones in mapped chains and store in the current retarget pose.
	 * Raises a script error, and leaves the current retarget pose unchanged, if the retargeter cannot be initialized with its source and target meshes or has no mapped chains.
	 * @param Retargeter the IK Retargeter to change
	 * @param SourceOrTarget Specifies whether to align bones in the source or target skeleton
	 * @param Method The method to use for automatic alignment (defaults to ChainToChain) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AutoAlignAllBones(UIKRetargeter* Retargeter, ERetargetSourceOrTarget SourceOrTarget, const ERetargetAutoAlignMethod Method = ERetargetAutoAlignMethod::ChainToChain);

	/**
	 * Automatically align an array of bones and store in the current retarget pose.
	 * @param Retargeter the IK Retargeter to change
	 * @param BonesToAlign The array of bone names to align; bones not in mapped chains are ignored
	 * @param Method The method to use for automatic alignment
	 * @param SourceOrTarget Specifies whether to align bones in the source or target skeleton */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AutoAlignBones(UIKRetargeter* Retargeter, const TArray<FName>& BonesToAlign, const ERetargetAutoAlignMethod Method, ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Moves the entire skeleton vertically until the specified bone is the same height off the ground as in the reference pose.
	 * Raises a script error, and leaves the current retarget pose unchanged, if the skeleton has no bone with that name.
	 * @param Retargeter the IK Retargeter to change
	 * @param ReferenceBone The name of the bone to use as a reference for ground snapping
	 * @param SourceOrTarget Specifies whether the skeleton belongs to the source or target */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SnapBoneToGround(UIKRetargeter* Retargeter, FName ReferenceBone, ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get all the bone rotation offsets stored in a retarget pose. This reads any pose by name, not only the current one.
	 * A bone that is not in the map has no offset. Use GetRetargetPoses() to list the pose names.
	 * Raises a script error, and returns an empty map, if there is no pose with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param PoseName The name of the retarget pose to read
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return The local-space rotation offset of each bone that has one */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TMap<FName, FQuat> GetRetargetPoseBoneRotationOffsets(UIKRetargeter* Retargeter, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Get the translation offset on the retarget pelvis bone stored in a retarget pose. This reads any pose by name, not only the current one.
	 * Raises a script error, and returns a zero vector, if there is no pose with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param PoseName The name of the retarget pose to read
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return The global-space translation offset of the pelvis bone */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FVector GetRetargetPoseRootOffset(UIKRetargeter* Retargeter, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Set the rotation offset of a bone in a retarget pose. This changes any pose by name, not only the current one, and can be undone.
	 * Raises a script error, and changes nothing, if there is no pose with that name on that side, BoneName is None, or the side's preview mesh
	 * has no bone with that name.
	 * @param Retargeter the IK Retargeter to change
	 * @param PoseName The name of the retarget pose to change
	 * @param BoneName The name of the bone
	 * @param RotationOffset The local-space rotation offset of the bone (identity for no offset)
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the offset was set */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetPoseBoneRotationOffset(UIKRetargeter* Retargeter, const FName PoseName, const FName BoneName, const FQuat& RotationOffset, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Set the translation offset on the retarget pelvis bone in a retarget pose. This changes any pose by name, not only the current one, and
	 * can be undone.
	 * Raises a script error, and changes nothing, if there is no pose with that name on that side.
	 * @param Retargeter the IK Retargeter to change
	 * @param PoseName The name of the retarget pose to change
	 * @param TranslationOffset The global-space translation offset of the pelvis bone
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @return True if the offset was set */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetPoseRootOffset(UIKRetargeter* Retargeter, const FName PoseName, const FVector& TranslationOffset, const ERetargetSourceOrTarget SourceOrTarget);

	/**
	 * Create a retarget pose from a pose in a Pose Asset, the same way the retarget editor's Import Retarget Pose does, and make it the current pose.
	 * Each bone whose rotation differs from the preview mesh's reference pose gets a rotation offset, and the pelvis gets the translation offset.
	 * Raises a script error, and creates nothing, if the Pose Asset is missing, has no pose with that name or uses a skeleton that is not
	 * compatible with the preview mesh's, or if that side has no preview mesh or no IK Rig (which names the pelvis). It also raises, and creates
	 * nothing, if the Pose Asset is not available.
	 * @param Retargeter the IK Retargeter to change
	 * @param PoseAsset The Pose Asset to read the pose from
	 * @param PoseName The name of the pose in the Pose Asset
	 * @param SourceOrTarget Specifies whether to create the pose for the source or target skeleton
	 * @param NewRetargetPoseName The name of the new retarget pose (made unique); if None, the Pose Asset's name, as in the editor
	 * @return The name of the new retarget pose, or None if nothing was imported */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName ImportRetargetPoseFromPoseAsset(UIKRetargeter* Retargeter, UPoseAsset* PoseAsset, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget, const FName NewRetargetPoseName = NAME_None);

	/**
	 * Create a retarget pose from a frame of an animation sequence, the same way the retarget editor's Import Retarget Pose from Sequence does,
	 * and make it the current pose. The frame is evaluated on the preview mesh; each bone whose rotation differs from the reference pose gets a
	 * rotation offset, and the pelvis gets the translation offset.
	 * Raises a script error, and creates nothing, if the sequence is missing, has no frames, does not have that frame or uses a skeleton that is
	 * not compatible with the preview mesh's, or if that side has no preview mesh. It also raises, and creates nothing, if the sequence is not
	 * available.
	 * @param Retargeter the IK Retargeter to change
	 * @param Sequence The animation sequence to read the pose from
	 * @param Frame The frame to read, from 0 to the number of frames minus one
	 * @param SourceOrTarget Specifies whether to create the pose for the source or target skeleton
	 * @param NewRetargetPoseName The name of the new retarget pose (made unique); if None, ImportedRetargetPose, as in the editor
	 * @return The name of the new retarget pose, or None if nothing was imported */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName ImportRetargetPoseFromAnimSequence(UIKRetargeter* Retargeter, UAnimSequence* Sequence, const int32 Frame, const ERetargetSourceOrTarget SourceOrTarget, const FName NewRetargetPoseName = NAME_None);

	/**
	 * Create a Pose Asset holding a retarget pose, like the retarget editor's Export Retarget Pose. The asset is created in memory and not saved,
	 * as in the editor; save it with the editor asset library. It uses the preview mesh's skeleton and holds one pose with a unique name (read it
	 * with the Pose Asset's get_pose_names). The pose is the preview mesh's reference pose with the retarget pose's offsets applied as the retargeter
	 * applies them, except that bone scales are kept (the retargeter's own pose drops them). ImportRetargetPoseFromPoseAsset gives the same
	 * retarget pose back for offsets of 0.05 degrees or more on the pelvis and the bones below it; an offset on a bone above the pelvis comes back
	 * folded into the pelvis offset.
	 * Raises a script error, and creates nothing, if there is no retarget pose with that name, that side has no preview mesh, the asset path is
	 * not a valid long package path (for example /Game/Poses/PA_RetargetPose), the folder is not writable or not available, or an asset already
	 * exists there.
	 * @param Retargeter the IK Retargeter to change
	 * @param RetargetPoseName The name of the retarget pose to export
	 * @param SourceOrTarget Specifies whether the pose belongs to the source or target skeleton
	 * @param AssetPath The long package path of the new Pose Asset, or its virtual path as the Content Browser shows it
	 * @return The new Pose Asset, or None if nothing was exported */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UPoseAsset* ExportRetargetPoseToPoseAsset(UIKRetargeter* Retargeter, const FName RetargetPoseName, const ERetargetSourceOrTarget SourceOrTarget, const FString& AssetPath);

	/**
	 * Add a new override set to store retarget op setting overrides.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName    The name of the new set.
	 * @return The name of the new retarget override set (guaranteed unique). */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName AddNewRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName);

	/**
	 * Remove an override set by name.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName    The name of the override set to remove.
	 * @return True if the override set was removed, false otherwise. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName);

	/**
	 * Rename an existing override set.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName    The name of the override set to rename.
	 * @param InNewName            The new name.
	 * @return True if the override set was renamed, false otherwise. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RenameRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName, FName InNewName);

	/**
	 * Duplicate an existing override set, creating a new set with all the same property overrides.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName    The name of the override set to duplicate.
	 * @return The name of the new duplicated override set (guaranteed unique). */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName DuplicateRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName);

	/**
	 * Assign a parent to the given override set.
	 * NOTE: Override sets can be applied hierarchically to make for easy composition of property overrides.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName    The name of the override set to re-parent.
	 * @param InParentName         The new parent name or NAME_None.
	 * @return True if the override set was re-parented, false otherwise. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetParentOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName, FName InParentName);

	/**
	 * Get the name of the parent for the given override set.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOverrideSetName    The name of the override set.
	 * @return The name of the parent override set or NAME_None. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetParentOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName);

	/**
	 * Get the names of all the override sets in the retargeter. Use GetParentOverrideSet() to read how they are nested.
	 * @param Retargeter the IK Retargeter to read
	 * @return The names of the override sets. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetOverrideSetNames(UIKRetargeter* Retargeter);

	/**
	 * Set the given override set to be active by default (unless otherwise overridden by the user).
	 * Raises a script error, and returns false, if there is no override set with that name.
	 * @param Retargeter the IK Retargeter to change
	 * @return True if the override set was found and modified, false otherwise. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetOverrideSetActiveByDefault(UIKRetargeter* Retargeter, const FName InOverrideSetName, const bool bActiveByDefault);

	/**
	 * Get if the given override set is configured to be active by default.
	 * Raises a script error, and returns false, if there is no override set with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @return True if the override set was found and is active by default, false otherwise. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool GetOverrideSetActiveByDefault(UIKRetargeter* Retargeter, const FName InOverrideSetName);

	/**
	 * Get the paths of the properties of the given op that can be overridden, in the form AddPropertyOverrideToOp() takes. A path names a setting
	 * of the op ("TranslationAlpha"), or a setting inside an array entry ("ChainsToRetarget[2]->RotationAlpha" for one chain of the op).
	 * NOTE: a path into an array names the entry by its index, so the override applies to whichever chain is at that index: reordering the chains
	 * or assigning a different IK Rig can make it apply to a different chain.
	 * Raises a script error, and returns an empty list, if there is no op with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOpName The name of the op.
	 * @return The property paths that can be overridden. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetOverridablePropertyPaths(UIKRetargeter* Retargeter, const FName InOpName);

	/**
	 * Get the names of the ops that have property overrides in the given override set.
	 * Raises a script error, and returns an empty list, if there is no override set with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOverrideSetName The name of the override set.
	 * @return The names of the ops with overrides in the set. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetOpsWithOverrides(UIKRetargeter* Retargeter, const FName InOverrideSetName);

	/**
	 * Get the paths of the properties of the given op that are overridden in the given override set (empty if the op has no overrides in it).
	 * Raises a script error, and returns an empty list, if there is no override set with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the op.
	 * @return The overridden property paths. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetPropertyOverridePaths(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName);

	/**
	 * Add a property override for a specific op within a specific override set. The override takes the op's current value for the property;
	 * adding an override that already exists sets it to that value again.
	 * Raises a script error, and returns false, if there is no override set or op with that name, or the op has no property at that path that can
	 * be overridden (see GetOverridablePropertyPaths()).
	 * @param Retargeter the IK Retargeter to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool AddPropertyOverrideToOp(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Remove a given property override for a specific op within a specific override set.
	 * Raises a script error, and returns false, if there is no override set with that name or it has no override of that property on that op.
	 * @param Retargeter the IK Retargeter to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemovePropertyOverrideFromOp(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Remove all property overrides from all ops stored in the given override set.
	 * Raises a script error, and returns false, if there is no override set with that name.
	 * @param Retargeter the IK Retargeter to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveAllPropertyOverridesFromSet(UIKRetargeter* Retargeter, const FName InOverrideSetName);

	/**
	 * Returns true if the given override set has an override for the given property on the given op.
	 * Raises a script error, and returns false, if there is no override set with that name.
	 * @param Retargeter the IK Retargeter to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool HasPropertyOverride(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Get the value of a property override as text, in the form the property's type is written in (for example "0.5", "True" or
	 * "(X=0.000000,Y=0.000000,Z=10.000000)"). A curve-bound override uses this value where the curve is missing; a variable-bound override
	 * uses the variable instead.
	 * Raises a script error, and returns an empty string, if the override set does not exist or has no override of that property on that op.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the op.
	 * @param InPropertyPath The path of the overridden property.
	 * @return The value of the override. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FString GetPropertyOverrideValue(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Set the value of a property override from text, in the form GetPropertyOverrideValue() returns.
	 * Raises a script error, and changes nothing, if the override set does not exist or has no override of that property on that op, or the text
	 * is not a value of the property's type. It also raises, and changes nothing, if the text holds an asset reference (directly, or nested in a
	 * struct, array, set or map), other than the one in the same place in the override's value, that the editor's asset reference filter does
	 * not let this retargeter reference. A soft reference is judged by its path, without loading the asset, even when no asset is there.
	 * It also raises, and changes nothing, if the text names an asset that is not available;
	 * the paths in the text are judged before the text is read, so such an asset is not loaded.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the op.
	 * @param InPropertyPath The path of the overridden property.
	 * @param InValue The new value as text.
	 * @return True if the value was set. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetPropertyOverrideValue(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath, const FString& InValue);

	/**
	 * Bind a property override to a curve, so that while the retargeter runs the curve's value drives the property. This removes a variable binding.
	 * Where the curve is missing, the override's stored value is used (see GetPropertyOverrideValue()).
	 * Raises a script error, and returns false, if the override set does not exist or has no override of that property on that op, or the property is
	 * not numeric.
	 * @param Retargeter the IK Retargeter to change
	 * @param InCurveName The name of the curve to bind. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool BindPropertyOverrideToCurve(UIKRetargeter* Retargeter, const FName& InCurveName, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Bind the given variable to the given property override. This removes a curve binding.
	 * Raises a script error, and returns false, if the override set does not exist or has no override of that property on that op, there is no variable
	 * with that name, or the variable's type cannot be bound to the property's type.
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The name of the variable to bind. Use NAME_None to unbind.
	 * @param InOverrideSetName The name of the override set containing the op.
	 * @param InOpName The name of the specific retarget op containing the property.
	 * @param InPropertyPath The leaf property path within the op settings.
	 * @return true if the binding was successful, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool BindPropertyOverrideToVariable(UIKRetargeter* Retargeter, const FName InVariableName, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Clear all bindings on the given property override.
	 * Raises a script error, and returns false, if the override set does not exist or has no override of that property on that op.
	 * An override that is not bound returns false without raising.
	 * @param Retargeter the IK Retargeter to change
	 * @param InOverrideSetName The name of the override set containing the op.
	 * @param InOpName The name of the specific retarget op containing the property.
	 * @param InPropertyPath The leaf property path within the op settings.
	 * @return true if the binding was found and cleared, false otherwise */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool ClearPropertyOverrideBinding(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Get the name of the curve bound to the given property override.
	 * Raises a script error, and returns None, if the override set does not exist or has no override of that property on that op.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the operation.
	 * @param InPropertyPath The specific property path to check.
	 * @return The name of the bound curve, or NAME_None if it is not bound to a curve. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetCurveBoundToPropertyOverride(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Get the name of the variable bound to the given property override.
	 * Raises a script error, and returns None, if the override set does not exist or has no override of that property on that op.
	 * @param Retargeter the IK Retargeter to read
	 * @param InOverrideSetName The name of the override set.
	 * @param InOpName The name of the operation.
	 * @param InPropertyPath The specific property path to check.
	 * @return The name of the bound variable, or NAME_None if it is not bound to a variable. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetVariableBoundToPropertyOverride(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath);

	/**
	 * Get the names of all the variables in this retarget asset.
	 * @param Retargeter the IK Retargeter to read
	 * @return The names of the variables. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetVariableNames(UIKRetargeter* Retargeter);

	/**
	 * Adds a new variable to the retargeter's variable container (defaults to float type)
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The desired name for the new variable (if Name_None, a default name is created)
	 * @return The actual name assigned to the variable (may be suffixed if a name collision occurred). */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName AddNewVariable(UIKRetargeter* Retargeter, const FName InVariableName);

	/**
	 * Deletes a variable from the retargeter and clears any associated property bindings.
	 * Raises a script error, and returns false, if there is no variable with that name.
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The name of the variable to remove.
	 * @return True if the variable was found and successfully removed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool DeleteVariable(UIKRetargeter* Retargeter, const FName InVariableName);

	/**
	 * Renames an existing variable and updates all internal property bindings to reflect the new name.
	 * Invalid characters in the new name are replaced with underscores, as they are when a name is typed in the Variables tab ("My Var" becomes
	 * "My_Var"); use GetVariableNames() to read the result.
	 * Raises a script error, and changes nothing, if there is no variable with that name, or the new name is None, is taken, or only changes the
	 * case of the old one (variable names ignore case).
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The current name of the variable.
	 * @param InNewName The new name to assign to the variable.
	 * @return True if the rename was successful. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RenameVariable(UIKRetargeter* Retargeter, const FName InVariableName, const FName InNewName);

	/**
	 * Check if a variable with the given name exists in this asset.
	 * @param Retargeter the IK Retargeter to read
	 * @param InVariableName The name to check.
	 * @return True if the variable exists in the property bag. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool GetVariableExists(UIKRetargeter* Retargeter, const FName InVariableName);

	/**
	 * Get the type of a variable.
	 * Raises a script error, and returns None, if there is no variable with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InVariableName The name of the variable.
	 * @return The type of the variable. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static EPropertyBagPropertyType GetVariableValueType(UIKRetargeter* Retargeter, const FName InVariableName);

	/**
	 * Get the enum, struct or class that completes the type of a variable whose type is Enum, Struct, Object, SoftObject, Class or SoftClass
	 * (null for the other types).
	 * Raises a script error, and returns null, if there is no variable with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InVariableName The name of the variable.
	 * @return The enum, struct or class of the variable's type. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UObject* GetVariableValueTypeObject(UIKRetargeter* Retargeter, const FName InVariableName);

	/**
	 * Change the type of a variable, as picking a type in the Variables tab does. Bindings to properties of a type the variable can no longer bind to
	 * are removed.
	 * Raises a script error, and changes nothing, if there is no variable with that name, InValueType is None, or InValueTypeObject does not suit the
	 * type: Enum takes an enum, Struct a struct, Object, SoftObject, Class and SoftClass a class, and the other types take none. It also raises,
	 * and changes nothing, if the editor's asset reference filter does not let this retargeter reference InValueTypeObject; the type object the
	 * variable already has is not checked again. It raises too, and changes nothing, if InValueTypeObject is an asset (a user defined enum or
	 * struct, or a Blueprint class) that is not available.
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The name of the variable.
	 * @param InValueType The new type.
	 * @param InValueTypeObject The enum, struct or class that completes the type, if it needs one.
	 * @return True if the type was changed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetVariableValueType(UIKRetargeter* Retargeter, const FName InVariableName, const EPropertyBagPropertyType InValueType, UObject* InValueTypeObject = nullptr);

	/**
	 * Make a variable hold one value, an array, a set or a map of values of its type, as the container picker in the Variables tab does. The
	 * variable keeps its value type; a map's values are of that type, and its keys of InMapKeyType. Bindings to properties of a type the variable
	 * can no longer bind to are removed. SetVariableValueType() makes the variable hold one value again, so set the value type first.
	 * Raises a script error, and changes nothing, if there is no variable with that name, InContainerType is not a container type, a set's value
	 * type or a map's key type cannot be hashed (Bool, Text, and structs without a hash), InMapKeyType is not a type, InMapKeyTypeObject does not
	 * suit InMapKeyType (as for SetVariableValueType()), or InMapKeyTypeObject is given for a container that is not a map. It also raises, and
	 * changes nothing, if InMapKeyTypeObject is not available, or the editor's asset reference filter does not
	 * let this retargeter reference it.
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The name of the variable.
	 * @param InContainerType None for one value, Array, Set or Map.
	 * @param InMapKeyType The type of a map's keys (Name unless given). Only a map has keys, so the other containers do not use it.
	 * @param InMapKeyTypeObject The enum, struct or class that completes a map's key type, if it needs one.
	 * @return True if the variable holds the container. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetVariableContainerType(UIKRetargeter* Retargeter, const FName InVariableName, const EPropertyBagContainerType InContainerType, const EPropertyBagPropertyType InMapKeyType = EPropertyBagPropertyType::Name, UObject* InMapKeyTypeObject = nullptr);

	/**
	 * Get the default value of a variable as text, in the form its type is written in (for example "0.500000" or "True").
	 * Raises a script error, and returns an empty string, if there is no variable with that name.
	 * @param Retargeter the IK Retargeter to read
	 * @param InVariableName The name of the variable.
	 * @return The default value. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FString GetVariableDefaultValue(UIKRetargeter* Retargeter, const FName InVariableName);

	/**
	 * Set the default value of a variable from text, in the form GetVariableDefaultValue() returns.
	 * Raises a script error, and changes nothing, if there is no variable with that name or the text is not a value of the variable's type.
	 * It also raises, and changes nothing, if the text holds an asset reference (directly, or nested in a struct, array, set or map), other than
	 * the one in the same place in the variable's value, that the editor's asset reference filter does not let this retargeter reference. A soft
	 * reference is judged by its path, without loading the asset, even when no asset is there.
	 * It also raises, and changes nothing, if the text names an asset that is not available;
	 * the paths in the text are judged before the text is read, so such an asset is not loaded.
	 * @param Retargeter the IK Retargeter to change
	 * @param InVariableName The name of the variable.
	 * @param InValue The new default value as text.
	 * @return True if the value was set. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetVariableDefaultValue(UIKRetargeter* Retargeter, const FName InVariableName, const FString& InValue);
};
