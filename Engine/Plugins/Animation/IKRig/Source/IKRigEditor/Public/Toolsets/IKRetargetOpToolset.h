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

#include "IKRetargetOpToolset.generated.h"

/**
 * AI tools that read and change the settings of the ops in an IK Retargeter's op stack, by the op's name (see the IK Retargeter toolset
 * for adding, removing and listing ops). A tool raises a script error, and changes nothing, if the retargeter is missing, cannot be read or
 * changed, or has no op of that type with that name.
 * Generated from the script API by the IK Rig toolset generator; keep in step with the controllers.
 */
UCLASS(MinimalAPI)
class UIKRetargetOpToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Additive Pose op in its op stack
	 * @return FIKRetargetPoseOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetAdditivePoseOpSettings GetAdditivePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Additive Pose op in its op stack
	 * @param InSettings a FIKRetargetPoseOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetAdditivePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetAdditivePoseOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Align Pole Vector op in its op stack
	 * @return FIKRetargetAlignPoleVectorOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetAlignPoleVectorOpSettings GetAlignPoleVectorOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * In the editor, it raises a script error, and changes nothing, if the settings change the op's IK Rig to one the editor's asset reference filter
	 * does not let the retargeter reference (settings that keep the op's IK Rig are not checked).
	 * It leaves the op's IK Rig alone and names it if the settings change it, since changing it requires the op to reinitialize: use SetIKRig().
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Align Pole Vector op in its op stack
	 * @param InSettings a FIKRetargetAlignPoleVectorOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetAlignPoleVectorOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetAlignPoleVectorOpSettings InSettings);

	/**
	 * Set the target IK Rig whose chains this op aligns the pole vectors of. As with the editor's Assign IK Rig, the op updates its chain list to the new rig's chains.
	 * SetSettings() leaves the IK Rig alone, since changing it requires the op to reinitialize.
	 * In the editor, it also raises, and changes nothing, if the editor's asset reference filter does not let the retargeter reference the IK Rig.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Align Pole Vector op in its op stack
	 * @param InIKRig the target IK Rig for this op (None clears it) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetAlignPoleVectorOpIKRig(UIKRetargeter* Retargeter, const FName OpName, UIKRigDefinition* InIKRig = nullptr);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Blend To Source op in its op stack
	 * @return FIKBlendToSourceChainSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetBlendToSourceOpSettings GetBlendToSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Blend To Source op in its op stack
	 * @param InSettings a FIKBlendToSourceChainSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetBlendToSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetBlendToSourceOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack
	 * @return FIKRetargetCopyBasePoseOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetCopyBasePoseOpSettings GetCopyBasePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack
	 * @param InSettings a FIKRetargetCopyBasePoseOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetCopyBasePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetCopyBasePoseOpSettings InSettings);

	/**
	 * Set the name of the bone to use as the "Copy From Start" in the op
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetCopyBasePoseOpCopyFromStart(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneName);

	/**
	 * Get the name of the bone to use as the "Copy From Start" in the op
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetCopyBasePoseOpCopyFromStart(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Add a bone to the "BonesToExclude" array
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AddCopyBasePoseOpBoneToExclude(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneName);

	/**
	 * Get an array of all the excluded bones.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetCopyBasePoseOpBonesToExclude(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Reset the array of Bones to Exclude
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Copy Base Pose op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ResetCopyBasePoseOpBonesToExclude(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Curve Remap op in its op stack
	 * @return FIKRetargetCurveRemapOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetCurveRemapOpSettings GetCurveRemapOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Curve Remap op in its op stack
	 * @param InSettings a FIKRetargetCurveRemapOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetCurveRemapOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetCurveRemapOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the FK Chains op in its op stack
	 * @return FIKRetargetFKChainsOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetFKChainsOpSettings GetFKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * In the editor, it raises a script error, and changes nothing, if the settings change the op's IK Rig, or an IK Rig of its ChainMapping, to one
	 * the editor's asset reference filter does not let the retargeter reference (references the settings keep are not checked).
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the FK Chains op in its op stack
	 * @param InSettings a FIKRetargetFKChainsOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetFKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetFKChainsOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Filter Bone op in its op stack
	 * @return FIKRetargetPinBoneOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetFilterBoneOpSettings GetFilterBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Filter Bone op in its op stack
	 * @param InSettings a FIKRetargetPinBoneOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetFilterBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetFilterBoneOpSettings InSettings);

	/**
	 * Clear all the bones
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Filter Bone op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ClearFilterBoneOpBonesToFilter(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Add a target bone to filter.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Filter Bone op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void AddFilterBoneOpBoneToFilter(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetBone);

	/**
	 * Remove a target bone so it is no longer filtered (the first entry for it, if the list has more than one).
	 * Raises a script error, and changes nothing, if the bone is not being filtered.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Filter Bone op in its op stack
	 * @param InTargetBone the name of the bone to stop filtering */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void RemoveFilterBoneOpBoneToFilter(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetBone);

	/**
	 * Get all the bones currently stored in the op.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Filter Bone op in its op stack
	 * @return an array of target bone names */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TArray<FName> GetFilterBoneOpAllBonesToFilter(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Floor Constraint op in its op stack
	 * @return FIKRetargetFloorConstraintOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetFloorConstraintOpSettings GetFloorConstraintOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Floor Constraint op in its op stack
	 * @param InSettings a FIKRetargetFloorConstraintOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetFloorConstraintOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetFloorConstraintOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the IK Chains op in its op stack
	 * @return FIKRetargetIKChainsOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetIKChainsOpSettings GetIKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the IK Chains op in its op stack
	 * @param InSettings a FIKRetargetIKChainsOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetIKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetIKChainsOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Offset Goals op in its op stack
	 * @return FIKRetargetOffsetGoalsOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetOffsetGoalsOpSettings GetOffsetGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Offset Goals op in its op stack
	 * @param InSettings a FIKRetargetOffsetGoalsOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetOffsetGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetOffsetGoalsOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pelvis Motion op in its op stack
	 * @return FIKRetargetPelvisMotionOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetPelvisMotionOpSettings GetPelvisMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pelvis Motion op in its op stack
	 * @param InSettings a FIKRetargetPelvisMotionOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPelvisMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetPelvisMotionOpSettings InSettings);

	/**
	 * Set the pelvis bone for the source.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pelvis Motion op in its op stack
	 * @param InSourcePelvisBone the name of the pelvis bone on the source skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPelvisMotionOpSourcePelvisBone(UIKRetargeter* Retargeter, const FName OpName, const FName InSourcePelvisBone);

	/**
	 * Get the pelvis bone for the source.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pelvis Motion op in its op stack
	 * @return the name of the pelvis bone on the source skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetPelvisMotionOpSourcePelvisBone(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the pelvis bone for the target.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pelvis Motion op in its op stack
	 * @param InTargetPelvisBone the name of the pelvis bone on the target skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPelvisMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetPelvisBone);

	/**
	 * Get the pelvis bone for the target.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pelvis Motion op in its op stack
	 * @return the name of the pelvis bone on the target skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetPelvisMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pin Bone op in its op stack
	 * @return FIKRetargetPinBoneOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetPinBoneOpSettings GetPinBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pin Bone op in its op stack
	 * @param InSettings a FIKRetargetPinBoneOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPinBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetPinBoneOpSettings InSettings);

	/**
	 * Clear all the bone pairs
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pin Bone op in its op stack */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void ClearPinBoneOpAllBonePairs(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Add a pair of bones to copy animation between.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pin Bone op in its op stack
	 * @param InBoneToCopyFrom the name of the bone to copy animation from
	 * @param InBoneToCopyTo the name of the bone to apply animation to NOTE: if the bone to copy to is already present in the op, it will be updated with the new bone to copy from. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetPinBoneOpBonePair(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneToCopyFrom, const FName InBoneToCopyTo);

	/**
	 * Remove the bone pair that copies animation to a bone (the first one, if the list has more than one for that bone).
	 * Raises a script error, and changes nothing, if no pair copies animation to that bone.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pin Bone op in its op stack
	 * @param InBoneToCopyTo the bone the pair applies animation to (the key in GetAllBonePairs()) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void RemovePinBoneOpBonePair(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneToCopyTo);

	/**
	 * Get all the bone pairs currently stored in the op.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Pin Bone op in its op stack
	 * @return a map with target bones as keys and source bones as values. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static TMap<FName,FName> GetPinBoneOpAllBonePairs(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Retarget Pose op in its op stack
	 * @return FIKRetargetPoseOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetPoseOpSettings GetRetargetPoseOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Retarget Pose op in its op stack
	 * @param InSettings a FIKRetargetPoseOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRetargetPoseOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetPoseOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @return FIKRetargetRootMotionOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetRootMotionOpSettings GetRootMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @param InSettings a FIKRetargetRootMotionOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRootMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetRootMotionOpSettings InSettings);

	/**
	 * Set the root bone for the source.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @param InSourceRootBone the name of the root bone on the source skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRootMotionOpSourceRootBone(UIKRetargeter* Retargeter, const FName OpName, const FName InSourceRootBone);

	/**
	 * Get the root bone for the source.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @return the name of the root bone on the source skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRootMotionOpSourceRootBone(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the root bone for the target.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @param InTargetRootBone the name of the root bone on the target skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRootMotionOpTargetRootBone(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetRootBone);

	/**
	 * Get the root bone for the target.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @return the name of the root bone on the target skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRootMotionOpTargetRootBone(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the pelvis bone for the target.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @param InTargetPelvisBone the name of the pelvis bone on the target skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRootMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetPelvisBone);

	/**
	 * Get the pelvis bone for the target.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Root Motion op in its op stack
	 * @return the name of the pelvis bone on the target skeleton. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetRootMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Run IK Rig op in its op stack
	 * @return FIKRetargetRunIKRigOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetRunIKRigOpSettings GetRunIKRigOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * In the editor, it raises a script error, and changes nothing, if the settings change the op's IK Rig to one the editor's asset reference filter
	 * does not let the retargeter reference (settings that keep the op's IK Rig are not checked).
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Run IK Rig op in its op stack
	 * @param InSettings a FIKRetargetRunIKRigOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRunIKRigOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetRunIKRigOpSettings InSettings);

	/**
	 * Set the target IK Rig this op runs. As with the editor's Assign IK Rig, the op remaps its chains and regenerates its chain settings for the new rig,
	 * then its child ops update their chain settings to match.
	 * SetSettings() leaves the IK Rig alone, since changing it requires the op to reinitialize.
	 * In the editor, it also raises, and changes nothing, if the editor's asset reference filter does not let the retargeter reference the IK Rig.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Run IK Rig op in its op stack
	 * @param InIKRig the target IK Rig for this op to run (None clears it) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetRunIKRigOpIKRig(UIKRetargeter* Retargeter, const FName OpName, UIKRigDefinition* InIKRig = nullptr);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Scale Goals op in its op stack
	 * @return FIKRetargetScaleGoalsOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetScaleGoalsOpSettings GetScaleGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Scale Goals op in its op stack
	 * @param InSettings a FIKRetargetScaleGoalsOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetScaleGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetScaleGoalsOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Scale Source op in its op stack
	 * @return FIKRetargetScaleSourceOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetScaleSourceOpSettings GetScaleSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Scale Source op in its op stack
	 * @param InSettings a FIKRetargetScaleSourceOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetScaleSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetScaleSourceOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Speed Planting op in its op stack
	 * @return FIKRetargetSpeedPlantingOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetSpeedPlantingOpSettings GetSpeedPlantingOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Speed Planting op in its op stack
	 * @param InSettings a FIKRetargetSpeedPlantingOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetSpeedPlantingOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetSpeedPlantingOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Stretch Chain op in its op stack
	 * @return FIKRetargetStretchChainOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetStretchChainOpSettings GetStretchChainOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * In the editor, it raises a script error, and changes nothing, if the settings change the op's IK Rig to one the editor's asset reference filter
	 * does not let the retargeter reference (settings that keep the op's IK Rig are not checked).
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Stretch Chain op in its op stack
	 * @param InSettings a FIKRetargetStretchChainOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetStretchChainOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetStretchChainOpSettings InSettings);

	/**
	 * Set the target IK Rig this op stretches the chains of. As with the editor's Assign IK Rig, the op updates its chain list to the new rig's chains.
	 * SetSettings() leaves the IK Rig alone, since changing it requires the op to reinitialize.
	 * In the editor, it also raises, and changes nothing, if the editor's asset reference filter does not let the retargeter reference the IK Rig.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Stretch Chain op in its op stack
	 * @param InIKRig the target IK Rig for this op (None clears it) */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetStretchChainOpIKRig(UIKRetargeter* Retargeter, const FName OpName, UIKRigDefinition* InIKRig = nullptr);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Stride Warping op in its op stack
	 * @return FIKRetargetStrideWarpingOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetStrideWarpingOpSettings GetStrideWarpingOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the solver settings. Input is a custom struct type for this solver.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Stride Warping op in its op stack
	 * @param InSettings a FIKRetargetStrideWarpingOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetStrideWarpingOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetStrideWarpingOpSettings InSettings);

	/**
	 * Get the current op settings as a struct.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Weapon Goals op in its op stack
	 * @return FIKRetargetWeaponGoalsOpSettings struct with the current settings used by the op. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FIKRetargetWeaponGoalsOpSettings GetWeaponGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName);

	/**
	 * Set the op settings. Input is a custom struct type for this op.
	 * Applies every setting the op takes while it runs, and raises a script error naming any requested setting it could not apply (a chain entry
	 * for a chain the op does not have, or a field that has its own function on this controller); the other settings are still applied.
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Weapon Goals op in its op stack
	 * @param InSettings a FIKRetargetWeaponGoalsOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetWeaponGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetWeaponGoalsOpSettings InSettings);

	/**
	 * Get the bone the op uses for one of its weapon bones.
	 * Raises a script error, and returns None, if InWeaponBone is not one of the bones (Count).
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Weapon Goals op in its op stack
	 * @param InWeaponBone which of the op's bones to read
	 * @return the name of the bone the op uses for it */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static FName GetWeaponGoalsOpBone(UIKRetargeter* Retargeter, const FName OpName, const ERetargetWeaponBone InWeaponBone);

	/**
	 * Set the bone the op uses for one of its weapon bones.
	 * The bones are setup data and stay constant once the op is running: SetSettings() and retarget profiles applied at runtime leave them alone,
	 * so set them here on the op in the retargeter asset. (A retarget profile applied before the retargeter initializes copies every setting, bones included.)
	 * The bone is not checked here; the op warns about missing bones when it initializes.
	 * Raises a script error, and changes nothing, if InWeaponBone is not one of the bones (Count).
	 * @param Retargeter the IK Retargeter that has the op
	 * @param OpName the name of the Weapon Goals op in its op stack
	 * @param InWeaponBone which of the op's bones to set
	 * @param InBoneName the name of the bone to use for it */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static void SetWeaponGoalsOpBone(UIKRetargeter* Retargeter, const FName OpName, const ERetargetWeaponBone InWeaponBone, const FName InBoneName);
};
