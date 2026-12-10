// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IKRigStructViewer.h"
#include "Rig/IKRigDefinition.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Object.h"

#include "IKRigController.generated.h"

#define UE_API IKRIGEDITOR_API

class UIKRigStructViewer;
struct FAutoCharacterizeResults;
struct FAutoCharacterizer;
struct FAutoFBIKCreator;
struct FAutoFBIKResults;
struct FRetargetDefinition;
struct FIKRigInputSkeleton;
struct FReferenceSkeleton;
struct FIKRigSkeleton;
struct FIKRigSolverBase;
struct FIKRigBoneSettingsBase;
struct FIKRigGoalSettingsBase;
struct FInstancedStruct;
class UIKRigDefinition;
class UIKRigEffectorGoal;
class USkeletalMesh;
class USkeleton;
struct FBoneChain;


// What auto characterizing an IK Rig's skeletal mesh found. Returned by UIKRigController::GetCharacterizationReport().
USTRUCT(BlueprintType)
struct FIKRigCharacterizationReport
{
	GENERATED_BODY()

	// true if the auto characterizer matched one of its known skeleton templates (the one named in BestTemplateName), false if it matched none,
	// or if the closest template shares bones with the skeleton but none of its retarget chains could be found on it
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	bool bUsedTemplate = false;

	// the template that most closely matched the skeleton (None if there was no match)
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	FName BestTemplateName = NAME_None;

	// the number of bones that matched the best template
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	int32 NumMatchingBones = 0;

	// how closely the best template matched the skeleton, from 0 to 1
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	float TemplateScore = 0.0f;

	// bones that are in the template but were not found in the skeleton
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	TArray<FName> MissingBones;

	// bones whose parent differs from the parent of the equivalent bone in the template
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	TArray<FName> BonesWithMissingParent;

	// for each spine or neck chain the characterizer made longer than the template's, the number of bones it added
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	TMap<FName, int32> ExpandedChains;

	// the retarget definition (pelvis, root motion bone and chains) the characterizer generated for the skeleton
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	FRetargetDefinition RetargetDefinition;
};

// What happened when UIKRigController::ApplyAutoFBIKWithReport() tried to set up Full Body IK.
USTRUCT(BlueprintType)
struct FIKRigAutoFBIKReport
{
	GENERATED_BODY()

	// true only if the whole setup was applied (the outcome is AllOk)
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	bool bSuccess = false;

	// one of AllOk, MissingMesh, UnknownSkeletonType (no template matched the skeleton), MissingPelvisBone (the template's pelvis is not in the skeleton)
	// or MissingChains (reserved: the setup does not produce it today)
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	FName Outcome = NAME_None;
};

// What UIKRigController::ValidateIKRig() found when it set the IK Rig up to run on a skeletal mesh.
USTRUCT(BlueprintType)
struct FIKRigValidationReport
{
	GENERATED_BODY()

	// true if the IK Rig can run on the skeletal mesh: it was set up and there are no errors (there may be warnings)
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	bool bIsValid = false;

	// the skeletal mesh the IK Rig was checked against (null if there was none)
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	TObjectPtr<USkeletalMesh> SkeletalMesh = nullptr;

	// problems that stop the IK Rig from running on the skeletal mesh
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	TArray<FString> Errors;

	// problems that do not stop it running but leave part of it without effect, for example a goal that no solver uses
	UPROPERTY(BlueprintReadOnly, Category = "IK Rig")
	TArray<FString> Warnings;
};

// A singleton (per-asset) class used to make modifications to a UIKRigDefinition asset
//
// All modifications to an IKRigDefinition must go through this controller.
//
// Editors can subscribe to the callbacks on this controller to be notified of changes that require reinitialization
// of a running IK Rig processor instance.
// The API here is split into public/scripting sections which are accessible from Blueprint/Python and sections that
// are only relevant to editors in C++.
UCLASS(MinimalAPI, BlueprintType, hidecategories = UObject)
class UIKRigController : public UObject
{
	GENERATED_BODY()

public:

	UE_API UIKRigController();

	//
	// GENERAL PUBLIC/SCRIPTING API
	//
	
	// Use this to get the controller for the given IKRig
	UFUNCTION(BlueprintCallable, Category="IK Rig", meta = (DisplayName = "Get IK Rig Controller"))
	static UE_API UIKRigController* GetController(const UIKRigDefinition* InIKRigDefinition);
	
	// Sets the preview mesh to use. Loads the hierarchy into the asset's IKRigSkeleton.
	// Returns true if the mesh was able to be set. False if it was incompatible for any reason.
	// Raises a script error, and changes nothing, if the editor's asset reference filter does not let this IK Rig reference the mesh
	// (the asset pickers in the editor would not offer it), or, while a filter is bound, if called on another thread than the game thread.
	// Passing None, or the IK Rig's own preview mesh (to rebuild its hierarchy from the mesh), is always allowed by that filter.
	// It also raises, and changes nothing, if the mesh is not available.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig", meta = (DisplayName = "Set IK Rig Skeletal Mesh"))
	UE_API bool SetSkeletalMesh(USkeletalMesh* SkeletalMesh) const;

	// Get the skeletal mesh this asset is initialized with 
	UFUNCTION(BlueprintCallable, Category="IK Rig", meta = (DisplayName = "Get IK Rig Skeletal Mesh"))
	UE_API USkeletalMesh* GetSkeletalMesh() const;

	// Returns true if the provided skeletal mesh could be used with this IK Rig.
	// Raises a script error, and returns false, if the mesh is not available.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool IsSkeletalMeshCompatible(USkeletalMesh* SkeletalMeshToCheck) const;

	// Check whether the IK Rig can run on a skeletal mesh, and if not why, by setting it up the way the IK Rig editor and the animation nodes do.
	// The report has the errors and warnings that setup logs (the ones the IK Rig editor shows in its output log), plus a warning when the IK Rig
	// has retarget chains but no retarget root, and an error for each solver whose type no longer exists (the rig is not set up while it has one).
	// Problems with the IK Rig are returned in the report and raise no script error.
	// SkeletalMesh is the mesh to check against; if it is null, the IK Rig's own skeletal mesh is used (see GetSkeletalMesh()).
	// Raises a script error, and returns a report that is not valid and has the reason as its error, if that mesh is not available.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FIKRigValidationReport ValidateIKRig(USkeletalMesh* SkeletalMesh = nullptr) const;

	//
	// GENERAL C++ ONLY API
	//
	
	// Get the asset this controller controls.
	// Warning: Do not use for general editing of the data model.
	// If you need to make modifications to the asset, do so through the API provided by this controller. 
	UE_API UIKRigDefinition* GetAsset() const;
	UE_API TObjectPtr<UIKRigDefinition>& GetAssetPtr();  
	
	// force all currently connected processors to reinitialize using latest asset state 
	UE_API void BroadcastNeedsReinitialized() const;
	
	//
	// SKELETON C++ ONLY API
	//
	
	// Get read-access to the IKRig skeleton representation 
	UE_API const FIKRigSkeleton& GetIKRigSkeleton() const;

	//
	// SOLVERS PUBLIC/SCRIPTING API
	//

	// Add a new solver of the given type to the bottom of the stack. Returns the stack index.
	// The type here is the full package path of the UStruct type. For example: /Script/IKRig.IKRigFullBodyIKSolver
	// GetSolverTypes() lists the valid paths.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API int32 AddSolver(const FString InIKRigSolverType) const;

	// Remove the solver at the given stack index. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool RemoveSolver(const int32 SolverIndex) const;

	// Get the number of solvers in the stack. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API int32 GetNumSolvers() const;

	// Move the solver at the given index to the target index. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool MoveSolverInStack(int32 SolverToMoveIndex, int32 TargetSolverIndex) const;

	// Set enabled/disabled status of the given solver. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetSolverEnabled(int32 SolverIndex, bool bIsEnabled) const;

	// Get enabled status of the given solver. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool GetSolverEnabled(int32 SolverIndex) const;

	// Set the root bone on a given solver. (not all solvers support root bones, checks CanSetStartBone() first) 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetStartBone(const FName RootBoneName, int32 SolverIndex) const;

	// Get the name of the root bone on a given solver. (not all solvers support start bones, checks CanSetStartBone() first) 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FName GetStartBone(int32 SolverIndex) const;

	// Set the end bone on a given solver. (not all solvers require extra end bones, checks CanSetEndBone() first) 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetEndBone(const FName EndBoneName, int32 SolverIndex) const;

	// Get the name of the end bone on a given solver. (not all solvers require extra end bones, checks CanSetEndBone() first) 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FName GetEndBone(int32 SolverIndex) const;

	// Get a controller to customize the settings for a given solver in the stack 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API UIKRigSolverControllerBase* GetSolverController(int32 SolverIndex);

	// Get the index for a given solver in the stack
	// The input here is a solver controller (as returned by GetSolverController())
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API int32 GetIndexOfSolver(UIKRigSolverControllerBase* InController);

	// Get the types of solver that can be added to the stack, as the full package path of each UStruct type (the form AddSolver() takes).
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API TArray<FString> GetSolverTypes() const;

	// Get the type of the solver at the given stack index, as the full package path of its UStruct type (the form AddSolver() takes).
	// Raises a script error if there is no solver at SolverIndex.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FString GetSolverType(int32 SolverIndex) const;

	// Get the display name of the solver at the given stack index, for example "Full Body IK".
	// Raises a script error if there is no solver at SolverIndex.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FString GetSolverName(int32 SolverIndex) const;

	//
	// SOLVERS C++ ONLY API
	//

	// Add a solver to the IK Rig asset's solver stack
	UE_API int32 AddSolver(UScriptStruct* InIKRigSolverType) const;

	// Get access to the given solver. 
	UE_API FIKRigSolverBase* GetSolverAtIndex(int32 Index) const;

	// Get access to the instanced struct for a given solver. 
	UE_API FInstancedStruct* GetSolverStructAtIndex(int32 Index) const;

	// Get access to the given solver. 
	UE_API int32 GetIndexOfSolver(FIKRigSolverBase* Solver) const;
	
	// Get read-only access to the array of solvers. 
	UE_API const TArray<FIKRigSolverBase*> GetSolverArray() const;

	// Get unique label for a given solver. Returns dash separated index and name like so, "0 - SolverName". 
	UE_API FString GetSolverUniqueName(int32 SolverIndex) const;

	//
	// GOALS PUBLIC/SCRIPTING API
	//
	
	// Add a new Goal associated with the given Bone. GoalName must be unique. Bones can have multiple Goals (rare).
	// Raises a script error, returns NAME_None and adds nothing, if GoalName is None (None means no goal).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API FName AddNewGoal(const FName GoalName, const FName BoneName) const;

	// Remove the Goal by name. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool RemoveGoal(const FName GoalName) const;

	// Rename a Goal. Returns new name, which may be different after being sanitized.
	// Raises a script error, returns NAME_None and changes nothing, if there is no Goal named OldName, or if the new name is None (None means
	// no goal).
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API FName RenameGoal(const FName OldName, const FName PotentialNewName) const;

	// The the Bone that the given Goal should be parented to / associated with. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetGoalBone(const FName GoalName, const FName NewBoneName) const;

	// The the Bone associated with the given Goal. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FName GetBoneForGoal(const FName GoalName) const;

	// Get the Goal associated with the given Bone (may be NAME_None) 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FName GetGoalNameForBone(const FName BoneName) const;

	// Connect the given Goal to the given Solver. This creates an "Effector" with settings specific to this Solver.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool ConnectGoalToSolver(const FName GoalName, int32 SolverIndex) const;

	// Disconnect the given Goal from the given Solver. This removes the Effector that associates the Goal with the Solver.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool DisconnectGoalFromSolver(const FName GoalToRemove, int32 SolverIndex) const;

	// Returns true if the given Goal is connected to the given Solver. False otherwise. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool IsGoalConnectedToSolver(const FName GoalName, int32 SolverIndex) const;

	// Returns true if the given Goal is connected to ANY solver. False otherwise. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool IsGoalConnectedToAnySolver(const FName GoalName) const;

	// Get read-write access to the Goal with the given name.
	// The Goal is the rig's own object, so a change made to it directly (in Python, setting its properties) changes the rig, but cannot be undone
	// and does not reinitialize a running rig: prefer the controller's goal functions.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API UIKRigEffectorGoal* GetGoal(const FName GoalName) const;

	// Get access to the list of Goals.
	// The Goals are the rig's own objects (see GetGoal()); the list itself is a copy in Python and Blueprint.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API const TArray<UIKRigEffectorGoal*>& GetAllGoals() const;

	UE_DEPRECATED(5.6, "In 5.6+ each solver provides it's own controller. Use GetSolverController(SolverIndex).GetGoalSettings(GoalName) instead.")
	// Deprecated: returns nothing and raises a script error. Each solver has its own controller now: call GetSolverController(SolverIndex),
	// then GetGoalSettings(GoalName) on the solver controller it returns.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API UObject* GetGoalSettingsForSolver(const FName GoalName, int32 SolverIndex) const;

	// returns true if the goal has custom settings for the given solver
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool DoesSolverHaveCustomGoalSettings(const FName GoalName, int32 SolverIndex) const;

	// Get the Goals that have their own settings in the given Solver, in the order the Goals are listed.
	// Only some solvers keep settings per Goal (Full Body IK does); for the others the list is empty.
	// Raises a script error if there is no solver at SolverIndex.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API TArray<FName> GetGoalsWithSettings(int32 SolverIndex) const;

	// Get the global-space transform of the given Goal. This may be set by the user in the editor, or at runtime.
	// Raises a script error, and returns the identity transform, if there is no Goal with that name.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FTransform GetGoalCurrentTransform(const FName GoalName) const;

	// Set the Goal to the given global-space transform.
	// Raises a script error, and changes nothing, if there is no Goal with that name.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API void SetGoalCurrentTransform(const FName GoalName, const FTransform& Transform) const;

	// Reset all Goals back to the transforms of the bones they are attached to (the same as Reset Goals in the editor).
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API void ResetGoalTransforms() const;

	//
	// GOALS C++ ONLY API
	//
	
	// Get the index of the given Goal in the list of Goals. 
	UE_API int32 GetGoalIndex(const FName InGoalName, const ENameCase CompareMethod = ENameCase::IgnoreCase) const;

	// Reset initial goal transform 
	UE_API void ResetInitialGoalTransforms() const;

	// Ensure that the given name adheres to required standards for Goal names (no special characters etc..)
	static UE_API void SanitizeGoalName(FString& InOutName);

	// Add a suffix as needed to ensure the Goal name is unique 
	UE_API FName GetUniqueGoalName(const FName NameToMakeUnique) const;

	// Modify a Goal for a transaction. Returns true if Goal found.
	UE_API bool ModifyGoal(const FName GoalName) const;

	//
	// BONES PUBLIC/SCRIPTING API
	//

	// Include/exclude a bone from all the solvers. All bones are included by default. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetBoneExcluded(const FName BoneName, const bool bExclude) const;

	// Returns true if the given Bone is excluded, false otherwise. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool GetBoneExcluded(const FName BoneName) const;
	
	// Add settings to the given Bone/Solver.
	// Raises a script error, and changes nothing, if there is no solver at SolverIndex, the Bone is not in the skeleton, the Solver has no bone
	// settings, or the Bone already has settings in this Solver.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool AddBoneSetting(const FName BoneName, int32 SolverIndex) const;

	// Remove settings for the given Bone/Solver.
	// Raises a script error, and changes nothing, if there is no solver at SolverIndex, the Bone is not in the skeleton, or the Bone has no
	// settings in this Solver.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool RemoveBoneSetting(const FName BoneName, int32 SolverIndex) const;

	// Returns true if the given Bone has settings in any Solver. A Bone that is not in the skeleton has none.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API bool DoesBoneHaveSettings(const FName BoneName) const;

	// Get the Bones that have settings in the given Solver, in skeleton order.
	// Raises a script error if there is no solver at SolverIndex.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API TArray<FName> GetBonesWithSettings(int32 SolverIndex) const;

	// Get the global-space retarget pose transform of the given Bone.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FTransform GetRefPoseTransformOfBone(const FName BoneName) const;

	UE_DEPRECATED(5.6, "In 5.6+ each solver provides it's own controller. Use GetSolverController(SolverIndex).GetBoneSettings(BoneName) instead.")
	// Deprecated: returns nothing and raises a script error. Each solver has its own controller now: call GetSolverController(SolverIndex),
	// then GetBoneSettings(BoneName) on the solver controller it returns.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API UObject* GetBoneSettings(const FName BoneName, int32 SolverIndex) const;

	//
	// BONES C++ ONLY API
	//

	// Get the generic (Solver-specific) Bone settings UStruct for this Bone in the given Solver.
	UE_API FIKRigBoneSettingsBase* GetSettingsForBone(const FName BoneName, int32 SolverIndex) const;

	// Returns true if this Bone can have settings in the given Solver. 
	UE_API bool CanAddBoneSetting(const FName BoneName, int32 SolverIndex, FText* OutError = nullptr) const;

	// Returns true if settings for this Bone can be removed from the given Solver. 
	UE_API bool CanRemoveBoneSetting(const FName BoneName, int32 SolverIndex) const;

	//
	// RETARGETING PUBLIC/SCRIPTING API
	//

	// Add a new chain with the given Chain and Bone names. Returns newly created chain name (uniquified).
	// Only the ChainName is required: the bones and the Goal can be None and set later.
	// Raises a script error, returns NAME_None and adds nothing, if a bone is not in the skeleton or there is no Goal with that name.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API FName AddRetargetChain(const FName ChainName, const FName StartBoneName, const FName EndBoneName, const FName GoalName) const;

	// Remove a Chain with the given name. Returns true if a Chain was removed. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool RemoveRetargetChain(const FName ChainName) const;

	// Renamed the given Chain. Returns the new name.
	// Raises a script error, returns ChainName and changes nothing, if there is no Chain with that name.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API FName RenameRetargetChain(const FName ChainName, const FName NewChainName) const;

	// Set the Start Bone for the given Chain. Returns true if operation was successful. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetRetargetChainStartBone(const FName ChainName, const FName StartBoneName) const;

	// Set the End Bone for the given Chain. Returns true if operation was successful. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetRetargetChainEndBone(const FName ChainName, const FName EndBoneName) const;

	// Set the Goal for the given Chain. Returns true if operation was successful. 
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetRetargetChainGoal(const FName ChainName, const FName GoalName) const;

	// Get the Goal name for the given Chain. 
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FName GetRetargetChainGoal(const FName ChainName) const;

	// Get the Start Bone name for the given Chain.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
    UE_API FName GetRetargetChainStartBone(const FName ChainName) const;

	// Get the End Bone name for the given Chain.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
    UE_API FName GetRetargetChainEndBone(const FName ChainName) const;

	// Get read-only access to the list of Chains.
	// In Python (and Blueprint) this returns a copy: changing it does not change the rig. Change a chain with the SetRetargetChain functions.
	// In Python the start and end bones of a returned Chain are not attributes (only chain_name and ik_goal_name are):
	// use GetRetargetChainStartBone() and GetRetargetChainEndBone() with the chain's name to read them.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API const TArray<FBoneChain>& GetRetargetChains() const;

	// Sort the Chains from root to tip, based on the Start Bone of each Chain. This does not change how retargeting behaves.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API void SortRetargetChains() const;

	// Move the given Chain to the given position in the list of Chains (0 is the first). This does not change how retargeting behaves.
	// Raises a script error, and leaves the list as it was, if there is no Chain with that name or NewIndex is not a position in the list.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API void MoveRetargetChain(const FName ChainName, const int32 NewIndex) const;

	// Add a copy of the given Chain on the opposite side of the skeleton (the chain the editor's Mirror Chain makes), and return its name.
	// The new Chain gets the mirrored name and bones and takes the Goal that is on its end bone. The solvers are not changed: the new Goal is not
	// connected to any of them, so connect it with ConnectGoalToSolver() where it is needed.
	// Raises a script error, and adds nothing, if there is no Chain with that name, the Chain is not valid or is in the center of the skeleton,
	// or its bones have no mirrored equivalents.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FName MirrorRetargetChain(const FName ChainName) const;

	// Set the Pelvis Bone of the retargeting (can only be one). 
	// Raises a script error, and leaves the current Pelvis Bone as it was, if the bone is not in the skeleton. None clears it.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig", DisplayName="SetPelvisBone")
	UE_API bool SetRetargetRoot(const FName RootBoneName) const;

	// Get the name of the Pelvis Bone of the retargeting (can only be one). 
	UFUNCTION(BlueprintCallable, Category="IK Rig", DisplayName="GetPelvisBone")
	UE_API FName GetRetargetRoot() const;

	// Set the bone used to store root motion for the skeleton (could be different from the root of the hierarchy).
	// Raises a script error, and leaves the current bone as it was, if the bone is not in the skeleton. None clears it.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="IK Rig")
	UE_API bool SetRootMotionBone(const FName RootBoneName) const;

	// Get the bone used to store root motion for the skeleton (could be different from the root of the hierarchy).
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API FName GetRootMotionBone() const;

	// Analyse the skeleton to see if it matches a known template and automatically generates all retarget chains and sets the pelvis
	// Returns true if a matching skeletal template was found and the retarget definition for it was applied.
	// Returns false, and leaves the rig unchanged, if no template matched or the closest one has none of its chains on this skeleton
	// (GetCharacterizationReport() says which template came closest and which bones were missing).
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool ApplyAutoGeneratedRetargetDefinition();

	// Analyse the skeleton to see if it matches a known template and automatically generates a full body IK setup
	// Returns true if a matching skeletal template was found and the FBIK setup for it was applied.
	UFUNCTION(BlueprintCallable, Category="IK Rig")
	UE_API bool ApplyAutoFBIK();

	// Same as ApplyAutoFBIK(), and also reports why it did not succeed (see FIKRigAutoFBIKReport::Outcome for the possible outcomes).
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FIKRigAutoFBIKReport ApplyAutoFBIKWithReport();

	// Analyse the skeleton the same way ApplyAutoGeneratedRetargetDefinition() does, but only report what it found: which template matched
	// and how well, the bones that were missing, and the retarget definition it would apply. The rig is not changed.
	// Raises a script error if the rig has no skeletal mesh.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FIKRigCharacterizationReport GetCharacterizationReport() const;

	// Get a copy of the whole retarget definition: the root motion bone, the pelvis and every chain.
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API FRetargetDefinition GetRetargetDefinition() const;

	// Replace the whole retarget definition, for example with one read from another rig using GetRetargetDefinition().
	// Raises a script error, and leaves the rig as it was, if the root motion bone, the pelvis or the start or end bone of a chain is not in the skeleton
	// (None is allowed), or if two chains have the same name.
	// A Chain made in Python cannot be given its start and end bones (they are not attributes), so it would be applied with none: add new chains
	// with AddRetargetChain(), and use this to copy a definition read with GetRetargetDefinition().
	UFUNCTION(meta = (PythonCallable), Category="IK Rig")
	UE_API void ApplyRetargetDefinition(const FRetargetDefinition& RetargetDefinition) const;
	
	//
	// RETARGETING C++ ONLY API
	//

	// Replace the entire retarget definition (includes all bone chains and the pelvis setting)
	UE_API void SetRetargetDefinition(const FRetargetDefinition& RetargetDefinition) const;

	// Auto generates a retarget definition and returns the results
	UE_API void AutoGenerateRetargetDefinition(FAutoCharacterizeResults& Results) const;

	// Auto generates an FBIK setup for the current skeletal mesh
	UE_API void AutoGenerateFBIK(FAutoFBIKResults& Results) const;

	// Get read-only access to characterizer
	UE_API const FAutoCharacterizer& GetAutoCharacterizer() const;
	
	// Add a Chain with the given BoneChain settings. Returns newly created chain name.
	UE_API FName AddRetargetChainInternal(const FBoneChain& BoneChain) const;
	
	// Get read-only access to a single retarget chain with the given name 
	UE_API const FBoneChain* GetRetargetChainByName(const FName ChainName) const;
	
	// Get the name of the retarget chain that contains the given Bone. Returns NAME_None if Bone not in a Chain. 
	UE_API FName GetRetargetChainFromBone(const FName BoneName, const FIKRigSkeleton* OptionalSkeleton) const;

	// Get the name of the retarget chain that contains the given Goal. Returns NAME_None if Goal not in a Chain. 
	UE_API FName GetRetargetChainFromGoal(const FName GoalName) const;

	// Make unique name for a retargeting bone chain. Adds a numbered suffix to make it unique.
	UE_API FName GetUniqueRetargetChainName(FName NameToMakeUnique) const;

	// Returns true if this is a valid chain. Produces array of bone indices between start and end (inclusive).
	// Optionally provide a runtime skeleton from an IKRigProcessor to get indices for a running instance (otherwise uses stored hierarchy in asset)
	UE_API bool ValidateChain( const FName ChainName, const FIKRigSkeleton* OptionalSkeleton, TSet<int32>& OutChainIndices) const;

	// returns an array of wrappers to display structs in the details panel
	// NOTE: these are recycled by the editor using this controller (assumes one editor per asset)
	UE_API TArray<UIKRigStructWrapperBase*> GetStructWrappers(const int32 InNum, TSubclassOf<UIKRigStructWrapperBase> InType);

private:

	// Called whenever the rig is modified in such a way that would require re-initialization by dependent systems.
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnIKRigNeedsInitialized, UIKRigDefinition*);
	FOnIKRigNeedsInitialized IKRigNeedsInitialized;

	// Called whenever a retarget chain is added.
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRetargetChainAdded, UIKRigDefinition*);
	FOnRetargetChainAdded RetargetChainAdded;

	// Called whenever a retarget chain is removed.
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnRetargetChainRemoved, UIKRigDefinition*, const FName /*chain name*/);
	FOnRetargetChainRemoved RetargetChainRemoved;

	// Called whenever a retarget chain is renamed.
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnRetargetChainRenamed, UIKRigDefinition*, FName /*old name*/, FName /*new name*/);
	FOnRetargetChainRenamed RetargetChainRenamed;

public:
	
	FOnIKRigNeedsInitialized& OnIKRigNeedsInitialized(){ return IKRigNeedsInitialized; };
	FOnRetargetChainAdded& OnRetargetChainAdded(){ return RetargetChainAdded; };
	FOnRetargetChainRemoved& OnRetargetChainRemoved(){ return RetargetChainRemoved; };
	FOnRetargetChainRenamed& OnRetargetChainRenamed(){ return RetargetChainRenamed; };

private:

	// auto characterizer
	TUniquePtr<FAutoCharacterizer> AutoCharacterizer;

	// auto fbik generator
	TUniquePtr<FAutoFBIKCreator> AutoFBIKCreator;

	// prevent reinitializing from inner operations
	mutable int32 ReinitializeScopeCounter = 0;
	mutable bool bGoalsChangedInScope = false;

	// The actual IKRigDefinition asset that this Controller modifies. 
	UPROPERTY(transient)
	TObjectPtr<UIKRigDefinition> Asset = nullptr;

	// a pool of objects inheriting from UIKRigStructWrapperBase for editing various IK Rig struct types in a details view
	// NOTE: pool contains a bucket per settings type
	UPROPERTY(transient)
	FIKRigStructWrapperPool StructViewerPool;

	// Static global map of assets to their associated controller
	static UE_API TMap<UIKRigDefinition*, UIKRigController*> Controllers;

	// broadcast changes within the asset goals array
	UE_API void BroadcastGoalsChange() const;
	
	friend class UIKRigDefinition;
	friend struct FScopedReinitializeIKRig;
};

struct FScopedReinitializeIKRig
{
	FScopedReinitializeIKRig(const UIKRigController *InController, const bool bGoalsChanged=false)
	{
		InController->ReinitializeScopeCounter++;
		InController->bGoalsChangedInScope = bGoalsChanged ? true : InController->bGoalsChangedInScope;
		Controller = InController;
	}
	~FScopedReinitializeIKRig()
	{
		if (--Controller->ReinitializeScopeCounter == 0)
		{
			Controller->BroadcastNeedsReinitialized();
			
			if (Controller->bGoalsChangedInScope)
			{
				Controller->bGoalsChangedInScope = false;
				Controller->BroadcastGoalsChange();
			}
		}
	};

	const UIKRigController* Controller;
};

#undef UE_API
