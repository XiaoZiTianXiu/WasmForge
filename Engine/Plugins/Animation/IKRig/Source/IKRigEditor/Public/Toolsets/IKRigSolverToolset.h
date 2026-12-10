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
#include "Retargeter/RetargetOps/AdditivePoseOp.h"
#include "Retargeter/RetargetOps/AlignPoleVectorOp.h"
#include "Retargeter/RetargetOps/BlendToSourceOp.h"
#include "Retargeter/RetargetOps/CopyBasePoseOp.h"
#include "Retargeter/RetargetOps/CurveRemapOp.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/FilterBoneOp.h"
#include "Retargeter/RetargetOps/FloorConstraintOp.h"
#include "Retargeter/RetargetOps/IKChainsOp.h"
#include "Retargeter/RetargetOps/OffsetGoalsOp.h"
#include "Retargeter/RetargetOps/PelvisMotionOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RetargetPoseOp.h"
#include "Retargeter/RetargetOps/RootMotionGeneratorOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Retargeter/RetargetOps/ScaleGoalsOp.h"
#include "Retargeter/RetargetOps/ScaleSourceOp.h"
#include "Retargeter/RetargetOps/SpeedPlantingOp.h"
#include "Retargeter/RetargetOps/StretchChainOp.h"
#include "Retargeter/RetargetOps/StrideWarpingOp.h"
#include "Retargeter/RetargetOps/WeaponGoalsOp.h"
#include "Rig/Solvers/IKRigBodyMoverSolver.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "Rig/Solvers/IKRigLimbSolver.h"
#include "Rig/Solvers/IKRigPoleSolver.h"
#include "Rig/Solvers/IKRigSetTransform.h"
#include "Rig/Solvers/IKRigStretchLimb.h"

#include "IKRigSolverToolset.generated.h"

/**
 * AI tools that read and change the settings of an IK Rig's solvers, by the solver's index in the solver stack (see the IK Rig toolset
 * for adding, removing and listing solvers). A tool raises a script error, and changes nothing, if the IK Rig is missing, cannot be read
 * or changed, or has no solver of that type at that index.
 * Generated from the script API by the IK Rig toolset generator; keep in step with the controllers.
 */
UCLASS(MinimalAPI)
class UIKRigSolverToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Get the current solver settings as a struct.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Body Mover solver in its solver stack
	 * @return FIKRigBodyMoverSettings struct with the current settings used by the solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigBodyMoverSettings GetBodyMoverSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Body Mover solver in its solver stack
	 * @param InSettings a FIKRigBodyMoverSettings struct containing all the settings to apply to this solver */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetBodyMoverSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigBodyMoverSettings InSettings);

	/**
	 * Get the settings for the specified goal.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Body Mover solver in its solver stack
	 * @param InGoalName the name of the goal to get settings for
	 * @return FIKRigBodyMoverGoalSettings struct. Raises a script error, and returns an empty struct, if the goal is not connected to this solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigBodyMoverGoalSettings GetBodyMoverGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName);

	/**
	 * Set the settings for the specified goal.
	 * Raises a script error, and changes nothing, if the goal has no settings on this solver (connect it with the IK Rig controller's ConnectGoalToSolver()).
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Body Mover solver in its solver stack
	 * @param InGoalName: the name of the goal to assign the settings to.
	 * @param InSettings: a custom struct type with all the settings for a goal */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetBodyMoverGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName, FIKRigBodyMoverGoalSettings InSettings);

	/**
	 * Get the current solver settings as a struct.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Full Body IK solver in its solver stack
	 * @return FIKRigFBIKSettings struct with the current settings used by the solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigFBIKSettings GetFullBodyIKSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Full Body IK solver in its solver stack
	 * @param InSettings a FIKRigFBIKSettings struct containing all the settings to apply to this solver */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetFullBodyIKSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigFBIKSettings InSettings);

	/**
	 * Get the settings for the specified goal.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Full Body IK solver in its solver stack
	 * @param InGoalName the name of the goal to get settings for
	 * @return FIKRigFBIKGoalSettings struct. Raises a script error, and returns an empty struct, if the goal is not connected to this solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigFBIKGoalSettings GetFullBodyIKGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName);

	/**
	 * Set the settings for the specified goal.
	 * Raises a script error, and changes nothing, if the goal has no settings on this solver (connect it with the IK Rig controller's ConnectGoalToSolver()).
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Full Body IK solver in its solver stack
	 * @param InGoalName: the name of the goal to assign the settings to.
	 * @param InSettings: a custom struct type with all the settings for an FBIK goal */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetFullBodyIKGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName, FIKRigFBIKGoalSettings InSettings);

	/**
	 * Get the settings associated with a particular bone.
	 * Note that you must AddBoneSettings() using the IK Rig controller before a bone will have settings on it.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Full Body IK solver in its solver stack
	 * @param InBoneName the name of the bone to get settings for
	 * @return FIKRigFBIKBoneSettings struct holding all the settings for the specified bone. Raises a script error, and returns an empty struct for the bone, if the bone has no settings on this solver (add them with the IK Rig controller's AddBoneSetting). */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigFBIKBoneSettings GetFullBodyIKBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName);

	/**
	 * Apply settings to a given bone.
	 * Raises a script error, and changes nothing, if the bone has no settings on this solver (add them with the IK Rig controller's AddBoneSetting()).
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Full Body IK solver in its solver stack
	 * @param InBoneName the name of the bone to apply the settings to
	 * @param InSettings a FIKRigFBIKBoneSettings struct containing the settings */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetFullBodyIKBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName, FIKRigFBIKBoneSettings InSettings);

	/**
	 * Get the current solver settings as a struct.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Limb solver in its solver stack
	 * @return FIKRigLimbSolverSettings struct with the current settings used by the solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigLimbSolverSettings GetLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Limb solver in its solver stack
	 * @param InSettings a FIKRigLimbSolverSettings struct containing all the settings to apply to this solver */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigLimbSolverSettings InSettings);

	/**
	 * Get the current solver settings as a struct.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Pole solver in its solver stack
	 * @return FIKRigPoleSolverSettings struct with the current settings used by the solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigPoleSolverSettings GetPoleSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Pole solver in its solver stack
	 * @param InSettings a FIKRigPoleSolverSettings struct containing all the settings to apply to this solver */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPoleSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigPoleSolverSettings InSettings);

	/**
	 * Get the current solver settings as a struct.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Set Transform solver in its solver stack
	 * @return FIKRigSetTransformSettings struct with the current settings used by the solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigSetTransformSettings GetSetTransformSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Set Transform solver in its solver stack
	 * @param InSettings a FIKRigSetTransformSettings struct containing all the settings to apply to this solver */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetSetTransformSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigSetTransformSettings InSettings);

	/**
	 * Get the current solver settings as a struct.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Stretch Limb solver in its solver stack
	 * @return FIKRigStretchLimbSettings struct with the current settings used by the solver. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigStretchLimbSettings GetStretchLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * The start bone, end bone and goal are read only here: they follow the IK Rig controller's SetStartBone() and the goal connected to the solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Stretch Limb solver in its solver stack
	 * @param InSettings a FIKRigStretchLimbSettings struct containing all the settings to apply to this solver */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetStretchLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigStretchLimbSettings InSettings);

	/**
	 * Get the settings associated with a particular bone.
	 * Note that you must AddBoneSetting() using the IK Rig controller before a bone will have settings on it.
	 * Raises a script error, and returns default settings, if the bone has no settings on this solver.
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Stretch Limb solver in its solver stack
	 * @param InBoneName the name of the bone to get settings for
	 * @return FIKRigStretchLimbBoneSettings struct holding all the settings for the specified bone */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRigStretchLimbBoneSettings GetStretchLimbBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName);

	/**
	 * Apply settings to a given bone.
	 * Raises a script error, and changes nothing, if the bone has no settings on this solver (add them with the IK Rig controller's AddBoneSetting()).
	 * @param IKRig the IK Rig that has the solver
	 * @param SolverIndex the index of the Stretch Limb solver in its solver stack
	 * @param InBoneName the name of the bone to apply the settings to
	 * @param InSettings a FIKRigStretchLimbBoneSettings struct containing the settings */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetStretchLimbBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName, FIKRigStretchLimbBoneSettings InSettings);
};
