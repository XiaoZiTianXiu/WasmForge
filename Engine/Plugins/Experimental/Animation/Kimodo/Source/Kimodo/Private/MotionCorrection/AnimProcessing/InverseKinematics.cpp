// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - Call FQuat4f::FindBetweenVectors instead of the removed KimodoMath shortest arc helper, which picked a
//   fallback axis that was not orthogonal to the source vector in the antiparallel case.
// - Joint index parameters changed from uint32 to int32, and the abbreviated locals were renamed.
// - Relabeled the two bone diagram joints to match the renamed locals and corrected the OneBoneIK comment.
// - Replaced the CRT atan2f and acosf calls with FMath equivalents and fixed a comment typo.
// - Removed the redundant file scope using namespace declaration.

#include "InverseKinematics.h"
#include "MotionMath.h"

namespace UE::Kimodo::IK
{
	static float GetAngleWithTwoSideVectors(const FVector3f& VecLeft, const FVector3f& VecRight)
	{
		const FVector3f LeftNormal = VecLeft.GetSafeNormal();
		const FVector3f RightNormal = VecRight.GetSafeNormal();

		const float Cosine = FVector3f::DotProduct(LeftNormal, RightNormal);
		const float Sine = FVector3f::CrossProduct(LeftNormal, RightNormal).Size();

		return FMath::Atan2(Sine, Cosine); // in radian
	}

	static float GetAngleWithCosineRule(const float LengthLeft, const float LengthRight, const float LengthAcross)
	{
		float CosineValue = (LengthRight * LengthRight + LengthLeft * LengthLeft - LengthAcross * LengthAcross)
			/ (2.0f * LengthLeft * LengthRight);
		CosineValue = FMath::Clamp(CosineValue, -1.0f, 1.0f); // numerical stability. also avoid impossible triangles
		return FMath::Acos(CosineValue); // in radian
	}

	void TwoBoneIK(TArray<FTransform3f>& InOutPose,
	               const FTransform3f& RootTransform,
	               int32 JointIndex,
	               float Weight,
	               const FVector3f& Target,
	               const TArray<int32>& JointParents,
	               const FVector3f& HintOffset)
	{
		Weight = FMath::Clamp(Weight, 0.0f, 1.0f);
		if (!(Weight > 0.0f))
		{
			return;
		}

		// Two bone IK: the joints are labeled "r" (root), "m" (middle) and "e" (end) below:
		//  1. stage 1, bend joint r and joint m, so that |re| = |rt|, while vec_re maintain the same direction
		//  2. stage 2, rotate start joint r so that e and t are in the same place

		//  r                   r                   r             |
		//  |\                  |\                  |\            |
		//  | \                 |  \                | \           |
		//  |  \  (stage 1)     |   \  (stage 2)    |  \          |
		//  |   m               |    m              |   m         |
		//  |    \              |    |              |  /          |
		//  |     \             |     |             | /           |
		//  t      e            t      e            t(e)          |
		//  (r is the root joint, m is the middle joint and e is the end joint)
		//

		const int32 MiddleJointIndex = JointParents[JointIndex];
		if (MiddleJointIndex < 0)
		{
			return;
		}
		const int32 RootJointIndex = JointParents[MiddleJointIndex];
		if (RootJointIndex < 0)
		{
			return;
		}

		// Find the parent world transform of the root joint:
		FTransform3f RootParentWorldTransform = FTransform3f::Identity;
		int32 AncestorIndex = JointParents[RootJointIndex];
		while (AncestorIndex >= 0)
		{
			RootParentWorldTransform = RootParentWorldTransform * InOutPose[AncestorIndex];
			AncestorIndex = JointParents[AncestorIndex];
		}
		RootParentWorldTransform = RootParentWorldTransform * RootTransform;

		// Compute world space transforms of the root, middle and end joints:
		FTransform3f RootWorld = InOutPose[RootJointIndex] * RootParentWorldTransform;
		const FTransform3f MiddleWorld = InOutPose[MiddleJointIndex] * RootWorld;
		const FTransform3f EndWorld = InOutPose[JointIndex] * MiddleWorld;

		const FVector3f RootPosition = RootWorld.GetTranslation();
		const FVector3f MiddlePosition = MiddleWorld.GetTranslation();
		const FVector3f EndPosition = EndWorld.GetTranslation();
		const FVector3f TargetPosition = FMath::Lerp(EndPosition, Target, Weight);

		// step 1 (stage 1): extend / contract the joint chain to match the distance
		const float LengthEpsilon = 0.0001f; // numerical stability
		const float LengthRootToMiddle = (MiddlePosition - RootPosition).Size();
		const float LengthMiddleToEnd = (EndPosition - MiddlePosition).Size();
		float LengthRootToTarget = (RootPosition - TargetPosition).Size();
		// when not reachable, replace with maximum reachable length
		LengthRootToTarget = FMath::Clamp(LengthRootToTarget, LengthEpsilon, (LengthRootToMiddle + LengthMiddleToEnd) * 0.999f);

		// get the current angles
		const float AngleAtRootCurrent = GetAngleWithTwoSideVectors(RootPosition - MiddlePosition, RootPosition - EndPosition);
		const float AngleAtMiddleCurrent = GetAngleWithTwoSideVectors(MiddlePosition - RootPosition, MiddlePosition - EndPosition);
		// get the desired angles
		if (LengthRootToMiddle < LengthEpsilon || LengthMiddleToEnd < LengthEpsilon || LengthRootToTarget < LengthEpsilon)
		{
			return; // the length is too small. rejecting potentially numerically unstable requests.
		}
		const float AngleAtRootDesired = GetAngleWithCosineRule(LengthRootToMiddle, LengthRootToTarget, LengthMiddleToEnd);
		const float AngleAtMiddleDesired = GetAngleWithCosineRule(LengthRootToMiddle, LengthMiddleToEnd, LengthRootToTarget);

		// in the root joint's parent's space
		FVector3f RotationAxis = FVector3f::CrossProduct(
			EndPosition - RootPosition, MiddleWorld.TransformPosition(HintOffset) - RootPosition);
		const float AxisLength = RotationAxis.Size();
		if (AxisLength == 0.0f)
		{
			RotationAxis = FVector3f(0.0f, 0.0f, 1.0f);
		}
		else
		{
			RotationAxis /= AxisLength;
		}

		// get the rotation with axis in the local space of the root joint and the middle joint
		const FVector3f RotationAxisInMiddleSpace = MiddleWorld.GetRotation().UnrotateVector(RotationAxis);
		const FTransform3f RotateInMiddle(FQuat4f(RotationAxisInMiddleSpace, AngleAtMiddleDesired - AngleAtMiddleCurrent));

		InOutPose[MiddleJointIndex] = RotateInMiddle * InOutPose[MiddleJointIndex];

		const FVector3f RotationAxisInRootSpace = RootWorld.GetRotation().UnrotateVector(RotationAxis);
		const FTransform3f RotateInRoot(FQuat4f(RotationAxisInRootSpace, AngleAtRootDesired - AngleAtRootCurrent));

		InOutPose[RootJointIndex] = RotateInRoot * InOutPose[RootJointIndex];

		// recompute the root joint's world space transform as we're going to need it:
		RootWorld = InOutPose[RootJointIndex] * RootParentWorldTransform;

		// step 2 (stage 2): rotate the root joint so that the target and the end joint match. Stage 1
		// preserved the direction of the root to end vector, so the pre stage 1 end position still applies.
		const FVector3f RootToEndLocal = RootWorld.GetRotation().UnrotateVector(EndPosition - RootPosition);
		const FVector3f RootToTargetLocal = RootWorld.GetRotation().UnrotateVector(Target - RootPosition);
		const FTransform3f RotateStageTwo(FQuat4f::FindBetweenVectors(RootToEndLocal, RootToTargetLocal));

		InOutPose[RootJointIndex] = RotateStageTwo * InOutPose[RootJointIndex];
	}

	void OneBoneIK(TArray<FTransform3f>& InOutPose,
	               const FTransform3f& RootTransform,
	               int32 JointIndex,
	               float Weight,
	               const FVector3f& Target,
	               const TArray<int32>& JointParents)
	{
		Weight = FMath::Clamp(Weight, 0.0f, 1.0f);
		if (!(Weight > 0.0f))
		{
			return;
		}

		const int32 RootJointIndex = JointParents[JointIndex];
		if (RootJointIndex < 0)
		{
			return;
		}

		// Find the parent world transform of the root joint:
		FTransform3f RootParentWorldTransform = FTransform3f::Identity;
		int32 AncestorIndex = JointParents[RootJointIndex];
		while (AncestorIndex >= 0)
		{
			RootParentWorldTransform = RootParentWorldTransform * InOutPose[AncestorIndex];
			AncestorIndex = JointParents[AncestorIndex];
		}
		RootParentWorldTransform = RootParentWorldTransform * RootTransform;

		// Compute world space transforms of the root joint and the joint being driven:
		const FTransform3f RootWorld = InOutPose[RootJointIndex] * RootParentWorldTransform;
		const FTransform3f JointWorld = InOutPose[JointIndex] * RootWorld;

		const FVector3f RootToJointLocal =
			RootWorld.GetRotation().UnrotateVector(JointWorld.GetTranslation() - RootWorld.GetTranslation());
		const FVector3f RootToTargetLocal = RootWorld.GetRotation().UnrotateVector(Target - RootWorld.GetTranslation());

		const FQuat4f DeltaRotationLocal =
			KimodoMath::NLerp(FQuat4f::Identity, FQuat4f::FindBetweenVectors(RootToJointLocal, RootToTargetLocal), Weight);
		// Original applies "deltaRLocal * localRotation"; FQuat4f reverses the operands.
		InOutPose[RootJointIndex].SetRotation(InOutPose[RootJointIndex].GetRotation() * DeltaRotationLocal);
	}
} // namespace UE::Kimodo::IK
