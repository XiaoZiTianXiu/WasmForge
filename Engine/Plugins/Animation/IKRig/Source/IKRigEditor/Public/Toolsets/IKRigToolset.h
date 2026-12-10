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

#include "IKRigToolset.generated.h"

/**
 * AI tools that edit and inspect IK Rig assets: the preview mesh, solvers, goals, bone settings, retarget chains and the retarget root.
 * Each tool takes the IK Rig and does what the IK Rig controller function of the same name does (see UIKRigController). A tool raises a
 * script error, and changes nothing, if the IK Rig is missing, cannot be read, or (for an edit) cannot be changed.
 * Generated from the script API by the IK Rig toolset generator; keep in step with the controllers.
 */
UCLASS(MinimalAPI)
class UIKRigToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Create a new IK Rig rig asset at a specified location in your project's content folder.
	 * Raises a script error, and creates nothing, if the folder is not writable or not available.
	 * @param InDesiredPackagePath The package path to where the new IK Rig will be placed. (ie "/Game/MyIKRigs/")
	 * @param InAssetName The name of the new asset (ie "IK_MyNewRig") */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UIKRigDefinition* CreateIKRig(const FString& InPackagePath, const FString& InAssetName);

	/**
	 * Sets the preview mesh to use. Loads the hierarchy into the asset's IKRigSkeleton.
	 * Returns true if the mesh was able to be set. False if it was incompatible for any reason.
	 * Raises a script error, and changes nothing, if the editor's asset reference filter does not let this IK Rig reference the mesh
	 * (the asset pickers in the editor would not offer it), or, while a filter is bound, if called on another thread than the game thread.
	 * Passing None, or the IK Rig's own preview mesh (to rebuild its hierarchy from the mesh), is always allowed by that filter.
	 * It also raises, and changes nothing, if the mesh is not available.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetSkeletalMesh(UIKRigDefinition* IKRig, USkeletalMesh* SkeletalMesh);

	/**
	 * Get the skeletal mesh this asset is initialized with
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static USkeletalMesh* GetSkeletalMesh(UIKRigDefinition* IKRig);

	/**
	 * Returns true if the provided skeletal mesh could be used with this IK Rig.
	 * Raises a script error, and returns false, if the mesh is not available.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool IsSkeletalMeshCompatible(UIKRigDefinition* IKRig, USkeletalMesh* SkeletalMeshToCheck);

	/**
	 * Check whether the IK Rig can run on a skeletal mesh, and if not why, by setting it up the way the IK Rig editor and the animation nodes do.
	 * The report has the errors and warnings that setup logs (the ones the IK Rig editor shows in its output log), plus a warning when the IK Rig
	 * has retarget chains but no retarget root, and an error for each solver whose type no longer exists (the rig is not set up while it has one).
	 * Problems with the IK Rig are returned in the report and raise no script error.
	 * SkeletalMesh is the mesh to check against; if it is null, the IK Rig's own skeletal mesh is used (see GetSkeletalMesh()).
	 * Raises a script error, and returns a report that is not valid and has the reason as its error, if that mesh is not available.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigValidationReport ValidateIKRig(UIKRigDefinition* IKRig, USkeletalMesh* SkeletalMesh = nullptr);

	/**
	 * Add a new solver of the given type to the bottom of the stack. Returns the stack index.
	 * The type here is the full package path of the UStruct type. For example: /Script/IKRig.IKRigFullBodyIKSolver
	 * GetSolverTypes() lists the valid paths.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static int32 AddSolver(UIKRigDefinition* IKRig, const FString InIKRigSolverType);

	/**
	 * Remove the solver at the given stack index.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveSolver(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Get the number of solvers in the stack.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static int32 GetNumSolvers(UIKRigDefinition* IKRig);

	/**
	 * Move the solver at the given index to the target index.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool MoveSolverInStack(UIKRigDefinition* IKRig, int32 SolverToMoveIndex, int32 TargetSolverIndex);

	/**
	 * Set enabled/disabled status of the given solver.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetSolverEnabled(UIKRigDefinition* IKRig, int32 SolverIndex, bool bIsEnabled);

	/**
	 * Get enabled status of the given solver.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool GetSolverEnabled(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Set the root bone on a given solver. (not all solvers support root bones, checks CanSetStartBone() first)
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetStartBone(UIKRigDefinition* IKRig, const FName RootBoneName, int32 SolverIndex);

	/**
	 * Get the name of the root bone on a given solver. (not all solvers support start bones, checks CanSetStartBone() first)
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetStartBone(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Set the end bone on a given solver. (not all solvers require extra end bones, checks CanSetEndBone() first)
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetEndBone(UIKRigDefinition* IKRig, const FName EndBoneName, int32 SolverIndex);

	/**
	 * Get the name of the end bone on a given solver. (not all solvers require extra end bones, checks CanSetEndBone() first)
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetEndBone(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Get the types of solver that can be added to the stack, as the full package path of each UStruct type (the form AddSolver() takes).
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetSolverTypes(UIKRigDefinition* IKRig);

	/**
	 * Get the type of the solver at the given stack index, as the full package path of its UStruct type (the form AddSolver() takes).
	 * Raises a script error if there is no solver at SolverIndex.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FString GetSolverType(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Get the display name of the solver at the given stack index, for example "Full Body IK".
	 * Raises a script error if there is no solver at SolverIndex.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FString GetSolverName(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Add a new Goal associated with the given Bone. GoalName must be unique. Bones can have multiple Goals (rare).
	 * Raises a script error, returns NAME_None and adds nothing, if GoalName is None (None means no goal).
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName AddNewGoal(UIKRigDefinition* IKRig, const FName GoalName, const FName BoneName);

	/**
	 * Remove the Goal by name.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveGoal(UIKRigDefinition* IKRig, const FName GoalName);

	/**
	 * Rename a Goal. Returns new name, which may be different after being sanitized.
	 * Raises a script error, returns NAME_None and changes nothing, if there is no Goal named OldName, or if the new name is None (None means
	 * no goal).
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName RenameGoal(UIKRigDefinition* IKRig, const FName OldName, const FName PotentialNewName);

	/**
	 * The the Bone that the given Goal should be parented to / associated with.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetGoalBone(UIKRigDefinition* IKRig, const FName GoalName, const FName NewBoneName);

	/**
	 * The the Bone associated with the given Goal.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetBoneForGoal(UIKRigDefinition* IKRig, const FName GoalName);

	/**
	 * Get the Goal associated with the given Bone (may be NAME_None)
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetGoalNameForBone(UIKRigDefinition* IKRig, const FName BoneName);

	/**
	 * Connect the given Goal to the given Solver. This creates an "Effector" with settings specific to this Solver.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool ConnectGoalToSolver(UIKRigDefinition* IKRig, const FName GoalName, int32 SolverIndex);

	/**
	 * Disconnect the given Goal from the given Solver. This removes the Effector that associates the Goal with the Solver.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool DisconnectGoalFromSolver(UIKRigDefinition* IKRig, const FName GoalToRemove, int32 SolverIndex);

	/**
	 * Returns true if the given Goal is connected to the given Solver. False otherwise.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool IsGoalConnectedToSolver(UIKRigDefinition* IKRig, const FName GoalName, int32 SolverIndex);

	/**
	 * Returns true if the given Goal is connected to ANY solver. False otherwise.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool IsGoalConnectedToAnySolver(UIKRigDefinition* IKRig, const FName GoalName);

	/**
	 * returns true if the goal has custom settings for the given solver
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool DoesSolverHaveCustomGoalSettings(UIKRigDefinition* IKRig, const FName GoalName, int32 SolverIndex);

	/**
	 * Get the Goals that have their own settings in the given Solver, in the order the Goals are listed.
	 * Only some solvers keep settings per Goal (Full Body IK does); for the others the list is empty.
	 * Raises a script error if there is no solver at SolverIndex.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetGoalsWithSettings(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Get the global-space transform of the given Goal. This may be set by the user in the editor, or at runtime.
	 * Raises a script error, and returns the identity transform, if there is no Goal with that name.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FTransform GetGoalCurrentTransform(UIKRigDefinition* IKRig, const FName GoalName);

	/**
	 * Set the Goal to the given global-space transform.
	 * Raises a script error, and changes nothing, if there is no Goal with that name.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetGoalCurrentTransform(UIKRigDefinition* IKRig, const FName GoalName, const FTransform& Transform);

	/**
	 * Reset all Goals back to the transforms of the bones they are attached to (the same as Reset Goals in the editor).
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ResetGoalTransforms(UIKRigDefinition* IKRig);

	/**
	 * Include/exclude a bone from all the solvers. All bones are included by default.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetBoneExcluded(UIKRigDefinition* IKRig, const FName BoneName, const bool bExclude);

	/**
	 * Returns true if the given Bone is excluded, false otherwise.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool GetBoneExcluded(UIKRigDefinition* IKRig, const FName BoneName);

	/**
	 * Add settings to the given Bone/Solver.
	 * Raises a script error, and changes nothing, if there is no solver at SolverIndex, the Bone is not in the skeleton, the Solver has no bone
	 * settings, or the Bone already has settings in this Solver.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool AddBoneSetting(UIKRigDefinition* IKRig, const FName BoneName, int32 SolverIndex);

	/**
	 * Remove settings for the given Bone/Solver.
	 * Raises a script error, and changes nothing, if there is no solver at SolverIndex, the Bone is not in the skeleton, or the Bone has no
	 * settings in this Solver.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveBoneSetting(UIKRigDefinition* IKRig, const FName BoneName, int32 SolverIndex);

	/**
	 * Returns true if the given Bone has settings in any Solver. A Bone that is not in the skeleton has none.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static bool DoesBoneHaveSettings(UIKRigDefinition* IKRig, const FName BoneName);

	/**
	 * Get the Bones that have settings in the given Solver, in skeleton order.
	 * Raises a script error if there is no solver at SolverIndex.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetBonesWithSettings(UIKRigDefinition* IKRig, int32 SolverIndex);

	/**
	 * Get the global-space retarget pose transform of the given Bone.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FTransform GetRefPoseTransformOfBone(UIKRigDefinition* IKRig, const FName BoneName);

	/**
	 * Add a new chain with the given Chain and Bone names. Returns newly created chain name (uniquified).
	 * Only the ChainName is required: the bones and the Goal can be None and set later.
	 * Raises a script error, returns NAME_None and adds nothing, if a bone is not in the skeleton or there is no Goal with that name.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName AddRetargetChain(UIKRigDefinition* IKRig, const FName ChainName, const FName StartBoneName, const FName EndBoneName, const FName GoalName);

	/**
	 * Remove a Chain with the given name. Returns true if a Chain was removed.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool RemoveRetargetChain(UIKRigDefinition* IKRig, const FName ChainName);

	/**
	 * Renamed the given Chain. Returns the new name.
	 * Raises a script error, returns ChainName and changes nothing, if there is no Chain with that name.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName RenameRetargetChain(UIKRigDefinition* IKRig, const FName ChainName, const FName NewChainName);

	/**
	 * Set the Start Bone for the given Chain. Returns true if operation was successful.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetChainStartBone(UIKRigDefinition* IKRig, const FName ChainName, const FName StartBoneName);

	/**
	 * Set the End Bone for the given Chain. Returns true if operation was successful.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetChainEndBone(UIKRigDefinition* IKRig, const FName ChainName, const FName EndBoneName);

	/**
	 * Set the Goal for the given Chain. Returns true if operation was successful.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetChainGoal(UIKRigDefinition* IKRig, const FName ChainName, const FName GoalName);

	/**
	 * Get the Goal name for the given Chain.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRetargetChainGoal(UIKRigDefinition* IKRig, const FName ChainName);

	/**
	 * Get the Start Bone name for the given Chain.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRetargetChainStartBone(UIKRigDefinition* IKRig, const FName ChainName);

	/**
	 * Get the End Bone name for the given Chain.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRetargetChainEndBone(UIKRigDefinition* IKRig, const FName ChainName);

	/**
	 * Get read-only access to the list of Chains.
	 * In Python (and Blueprint) this returns a copy: changing it does not change the rig. Change a chain with the SetRetargetChain functions.
	 * In Python the start and end bones of a returned Chain are not attributes (only chain_name and ik_goal_name are):
	 * use GetRetargetChainStartBone() and GetRetargetChainEndBone() with the chain's name to read them.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FBoneChain> GetRetargetChains(UIKRigDefinition* IKRig);

	/**
	 * Sort the Chains from root to tip, based on the Start Bone of each Chain. This does not change how retargeting behaves.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SortRetargetChains(UIKRigDefinition* IKRig);

	/**
	 * Move the given Chain to the given position in the list of Chains (0 is the first). This does not change how retargeting behaves.
	 * Raises a script error, and leaves the list as it was, if there is no Chain with that name or NewIndex is not a position in the list.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void MoveRetargetChain(UIKRigDefinition* IKRig, const FName ChainName, const int32 NewIndex);

	/**
	 * Add a copy of the given Chain on the opposite side of the skeleton (the chain the editor's Mirror Chain makes), and return its name.
	 * The new Chain gets the mirrored name and bones and takes the Goal that is on its end bone. The solvers are not changed: the new Goal is not
	 * connected to any of them, so connect it with ConnectGoalToSolver() where it is needed.
	 * Raises a script error, and adds nothing, if there is no Chain with that name, the Chain is not valid or is in the center of the skeleton,
	 * or its bones have no mirrored equivalents.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FName MirrorRetargetChain(UIKRigDefinition* IKRig, const FName ChainName);

	/**
	 * Set the Pelvis Bone of the retargeting (can only be one).
	 * Raises a script error, and leaves the current Pelvis Bone as it was, if the bone is not in the skeleton. None clears it.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRetargetRoot(UIKRigDefinition* IKRig, const FName RootBoneName);

	/**
	 * Get the name of the Pelvis Bone of the retargeting (can only be one).
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRetargetRoot(UIKRigDefinition* IKRig);

	/**
	 * Set the bone used to store root motion for the skeleton (could be different from the root of the hierarchy).
	 * Raises a script error, and leaves the current bone as it was, if the bone is not in the skeleton. None clears it.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool SetRootMotionBone(UIKRigDefinition* IKRig, const FName RootBoneName);

	/**
	 * Get the bone used to store root motion for the skeleton (could be different from the root of the hierarchy).
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRootMotionBone(UIKRigDefinition* IKRig);

	/**
	 * Analyse the skeleton to see if it matches a known template and automatically generates all retarget chains and sets the pelvis
	 * Returns true if a matching skeletal template was found and the retarget definition for it was applied.
	 * Returns false, and leaves the rig unchanged, if no template matched or the closest one has none of its chains on this skeleton
	 * (GetCharacterizationReport() says which template came closest and which bones were missing).
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool ApplyAutoGeneratedRetargetDefinition(UIKRigDefinition* IKRig);

	/**
	 * Analyse the skeleton to see if it matches a known template and automatically generates a full body IK setup
	 * Returns true if a matching skeletal template was found and the FBIK setup for it was applied.
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static bool ApplyAutoFBIK(UIKRigDefinition* IKRig);

	/**
	 * Same as ApplyAutoFBIK(), and also reports why it did not succeed (see FIKRigAutoFBIKReport::Outcome for the possible outcomes).
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static FIKRigAutoFBIKReport ApplyAutoFBIKWithReport(UIKRigDefinition* IKRig);

	/**
	 * Analyse the skeleton the same way ApplyAutoGeneratedRetargetDefinition() does, but only report what it found: which template matched
	 * and how well, the bones that were missing, and the retarget definition it would apply. The rig is not changed.
	 * Raises a script error if the rig has no skeletal mesh.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigCharacterizationReport GetCharacterizationReport(UIKRigDefinition* IKRig);

	/**
	 * Get a copy of the whole retarget definition: the root motion bone, the pelvis and every chain.
	 * @param IKRig the IK Rig to read */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FRetargetDefinition GetRetargetDefinition(UIKRigDefinition* IKRig);

	/**
	 * Replace the whole retarget definition, for example with one read from another rig using GetRetargetDefinition().
	 * Raises a script error, and leaves the rig as it was, if the root motion bone, the pelvis or the start or end bone of a chain is not in the skeleton
	 * (None is allowed), or if two chains have the same name.
	 * A Chain made in Python cannot be given its start and end bones (they are not attributes), so it would be applied with none: add new chains
	 * with AddRetargetChain(), and use this to copy a definition read with GetRetargetDefinition().
	 * @param IKRig the IK Rig to change */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ApplyRetargetDefinition(UIKRigDefinition* IKRig, const FRetargetDefinition& RetargetDefinition);
};
