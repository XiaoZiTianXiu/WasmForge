// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Math/Transform.h"
#include "AnimGenOfflineControlRigAuthoring.h"

struct FReferenceSkeleton;
class UControlRig;
class URigHierarchy;
class USkeletalMesh;
class FText;

namespace UE::AnimGenOffline
{
	struct FControlRigPoseFit;

	// Shared imported bones must have matching parent chains for local pose transfer. Extra branches are allowed.
	bool IsRigHierarchyCompatible(const URigHierarchy& Hierarchy, const FReferenceSkeleton& Skeleton, FText& OutError);
	void RebaseControlRigPose(TArrayView<FTransform> ComponentSpacePose,
		const FTransform& SourceComponentTransform, const FTransform& TargetComponentTransform);

	/**
	 * Poses the controls of a rig so its forward solve reproduces a component space pose of the mesh.
	 *
	 * The bones take the pose, the backward solve sets the controls, and FitControlRigPose then fits the controls until the
	 * forward solve lands on the pose, see AnimGenOfflineControlRigPoseFit.h. No keys are written. The fit is steered by the
	 * bones that skin the mesh. A rig whose rest bones already match the mesh keeps the state its owner gave it, since setting
	 * the bones again can move the rest transforms of its controls for the import only. Other rigs take the bones of the mesh.
	 *
	 * @param ControlRig A rig with a backward solve, or an FK rig. An FK rig has one control per bone and takes the pose
	 *        through its backward solve alone, without a fit.
	 * @param Mesh The mesh whose reference skeleton ComponentSpacePose follows.
	 * @param ComponentSpacePose One component space transform per bone of Mesh.
	 * @param OutError The reason when the import fails, otherwise empty.
	 * @param ImportState Optional reuse between imports into the same rig, which skips the rig initialization.
	 * @param PoseFit The fit to start from and update. Without one the import uses the fit shared by all rigs made from the
	 *        same rig asset, or of the same class when there is no asset, that pose Mesh. Later imports then start from the
	 *        control modes and followers earlier ones found.
	 * @return True when the rig holds the fitted pose.
	 */
	bool ApplyControlRigPose(
		UControlRig& ControlRig,
		const USkeletalMesh& Mesh,
		TConstArrayView<FTransform> ComponentSpacePose,
		FText& OutError,
		FControlRigPoseImportState* ImportState = nullptr,
		FControlRigPoseFit* PoseFit = nullptr);
}
