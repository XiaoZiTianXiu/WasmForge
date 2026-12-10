// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Transform.h"
#include "Rigs/RigHierarchyDefines.h"
#include "UObject/NameTypes.h"

class UControlRig;
class URigHierarchy;

namespace UE::AnimGenOffline
{
	// A rig bone a pose import writes, with its target in parent space and in component space.
	struct FControlRigPoseFitBone
	{
		int32 RigBoneIndex = INDEX_NONE;
		FTransform LocalTransform;
		FTransform GlobalTransform;

		// Whether the error of this bone counts. A bone that skins nothing, such as an IK helper bone, takes the pose for the
		// backward solve but does not steer the fit, since no control may be able to place it.
		bool bMeasured = true;
	};

	// A discrete control value, such as an FK and IK switch, that the fit chose for a rig.
	struct FControlRigPoseFitMode
	{
		FName ControlName;
		FRigControlValue Value;
	};

	// A transform control whose rigid motion carries a bone, so a bone error converts into a control correction. Floor is the
	// error of the bone after the last correction toward zero error, which later imports accept without correcting.
	struct FControlRigPoseFitFollower
	{
		FName ControlName;
		FName BoneName;
		double Floor = 0.0;

		// The bone takes the rotation of the control and keeps its place, so only the rotation error is corrected.
		bool bRotationOnly = false;
	};

	// What a fit learned about a rig, by control and bone name, so it carries over to later imports and rebuilt rigs.
	struct FControlRigPoseFit
	{
		TArray<FControlRigPoseFitMode> Modes;

		// The value of every discrete control when the residual was measured, which the followers and their floors belong to.
		TArray<FControlRigPoseFitMode> DiscreteState;
		TArray<FControlRigPoseFitFollower> Followers;
		double Residual = 0.0;
		bool bHasModes = false;
		bool bFollowersProbed = false;
	};

	struct FControlRigPoseFitResult
	{
		double MaxError = 0.0;
		int32 NumForwardSolves = 0;
		int32 NumBackwardSolves = 0;
	};

	/**
	 * Fits the controls of a rig to a target pose, measured by the bones its forward solve produces.
	 *
	 * The backward solve gives the starting control values. The forward solve of those values is compared with the target
	 * pose bone by bone, as the position error plus the rotation error scaled to a lever of ten centimeters. When the
	 * forward solve misses the target, the fit minimizes that error in two stages, without knowing the rig.
	 * 1. Discrete controls, the bool controls and the integer controls with an enum, are searched locally, one control at a
	 *    time. Each trial is solved backward and forward again, and kept only when it lowers the squared error by more than a
	 *    squared millimeter, since animators see these switches keyed. Where that stalls, a control that changed the error on
	 *    its own is judged with the transform controls corrected under it as in stage 2, since a backward solve can leave a
	 *    mode unposed that can reach the pose. Last, such a control is tried together with a second control.
	 * 2. Transform controls are corrected by a fixed point iteration. A probe finds for each control the topmost bone that
	 *    follows the control rigidly, and the control then moves by the remaining error of that bone, parents first. A
	 *    correction that does not lower the error by more than the squared tolerance is undone.
	 * Every evaluation solves forward from the initial bone pose, the input Sequencer gives the rig, and repeats the solve
	 * until the bones settle, since a forward solve can rewrite controls and the rig keeps solving from what its last solve
	 * left. A bone the rig does not drive therefore keeps an error no control can remove. At the end the preferred
	 * Euler angles of rotation controls move onto the rotations they hold, nearest to their winding, since Sequencer keys those.
	 *
	 * @param ControlRig The rig to fit. It needs a backward solve.
	 * @param Hierarchy The hierarchy of ControlRig.
	 * @param Bones The rig bones the import writes, with their targets. The order must list parents before children.
	 * @param Fit Carries the chosen modes and the followers from earlier fits of the same rig. With modes, those are applied
	 *        first, and the mode search only runs again when the corrected error rises above the residual of the last search.
	 *        The modes list only the discrete controls a search moved off the value the rig came with, so every other
	 *        discrete control keeps the value the rig is given, such as the one Sequencer evaluates. When the discrete controls
	 *        then hold other values than the ones the residual was measured under, the residual and the followers are unknown
	 *        for that state, so the import searches the modes and probes the followers again and records the new state.
	 *        Follower bones at the floor the last correction toward zero error left are not corrected again.
	 *        The fit stops searching after a fixed number of forward solves and keeps the best pose it found by then. Fit
	 *        then keeps the modes of that pose and drops its followers, so the next import that misses the pose probes them
	 *        again under those modes and records their floors.
	 * @return The largest bone error in centimeters of the fitted pose, and the number of solves the fit ran. The rig holds the
	 *         settled pose, so keys made from its controls keep producing that pose while the rig solves on.
	 */
	FControlRigPoseFitResult FitControlRigPose(UControlRig& ControlRig, URigHierarchy& Hierarchy,
		TConstArrayView<FControlRigPoseFitBone> Bones, FControlRigPoseFit& Fit);
}
