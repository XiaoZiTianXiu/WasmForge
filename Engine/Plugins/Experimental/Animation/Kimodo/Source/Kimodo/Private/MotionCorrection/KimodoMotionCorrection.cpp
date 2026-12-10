// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc. to leave clips shorter than two frames unchanged.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - The left toe floor height is now measured from the left toe instead of reusing the right toe's.
// - The corrected root translations and joint rotations are sanitized on the way out, matching the input pass.
// - Switched the toe sentinel to INDEX_NONE and made the mask tests explicit comparisons.

// Bridges the raw-float boundary in KimodoMotionCorrection.h to the ported NVIDIA anim code.
// The boundary header stays free of UE and Kimodo types. This marshals into UE math.

#include "KimodoMotionCorrection.h"

#include "AnimProcessing/Utility.h"

#include "CoreMinimal.h"
#include "KimodoModule.h"

namespace
{
	// Mirrors strip_nan_inf in the original BindingsPython.cpp.
	float StripNanInf(float Value) noexcept
	{
		// IsFinite is false for both NaN and Inf.
		if (!FMath::IsFinite(Value))
		{
			return 0.0f;
		}
		return Value;
	}
} // namespace

namespace UE::Kimodo::KimodoMotionCorrection
{
	// Preserve the NVIDIA array layout and quaternion order while reporting invalid input to the worker.
	bool CorrectMotion(
		float* RootTranslations,
		int32 RootTranslationsNum,
		float* JointRotations,
		int32 JointRotationsNum,
		const float* RootTranslationsTarget,
		int32 RootTranslationsTargetNum,
		const float* JointRotationsTarget,
		int32 JointRotationsTargetNum,
		const float* FullPoseMask,
		const float* LeftHandMask,
		const float* RightHandMask,
		const float* LeftFootMask,
		const float* RightFootMask,
		const float* RootMask,
		int32 MaskNum,
		const float* Contacts,
		int32 ContactsNum,
		const int32* JointParents,
		int32 JointParentsNum,
		const float* JointRefTranslations,
		int32 JointRefTranslationsNum,
		const float* JointRefRotations,
		int32 JointRefRotationsNum,
		int32 LeftHandIdx,
		int32 RightHandIdx,
		int32 LeftFootIdx,
		int32 RightFootIdx,
		float ContactThreshold,
		float RootMargin,
		bool bHasDoubleAnkleJoints
	)
	{
		const int32 NumJoints = JointParentsNum;
		const int32 GenLength = MaskNum;
		// Input validation. The original threw across the pybind boundary.
		if (JointRefTranslationsNum != NumJoints * 3 || JointRefRotationsNum != NumJoints * 4)
		{
			UE_LOGF(LogKimodo, Error, "Joint ref arrays must match joint count.");
			return false;
		}
		if (LeftHandIdx < 0 || RightHandIdx < 0 || LeftFootIdx < 0 || RightFootIdx < 0 || LeftHandIdx >= NumJoints || RightHandIdx >= NumJoints
			|| LeftFootIdx >= NumJoints || RightFootIdx >= NumJoints)
		{
			UE_LOGF(LogKimodo, Error, "Hand/foot indices out of range.");
			return false;
		}
		if (RootTranslationsNum != 3 * GenLength || RootTranslationsTargetNum != 3 * GenLength || JointRotationsNum != 4 * NumJoints * GenLength
			|| JointRotationsTargetNum != 4 * NumJoints * GenLength || ContactsNum != 4 * GenLength)
		{
			UE_LOGF(LogKimodo, Error, "Input array sizes are inconsistent.");
			return false;
		}

		// Build the T-pose (default) local pose from the reference arrays.
		TArray<FTransform3f> DefaultPose;
		DefaultPose.Init(FTransform3f::Identity, NumJoints);
		for (int32 JointIndex = 0; JointIndex < NumJoints; ++JointIndex)
		{
			DefaultPose[JointIndex].SetTranslation(
				FVector3f(JointRefTranslations[JointIndex * 3 + 0], JointRefTranslations[JointIndex * 3 + 1],
					JointRefTranslations[JointIndex * 3 + 2])
			);
			// Reference rotations arrive as xyzw, matching the FQuat4f constructor order.
			DefaultPose[JointIndex].SetRotation(FQuat4f(
				JointRefRotations[JointIndex * 4 + 0],
				JointRefRotations[JointIndex * 4 + 1],
				JointRefRotations[JointIndex * 4 + 2],
				JointRefRotations[JointIndex * 4 + 3]
			));
		}

		TArray<int32> JointParentsVec;
		JointParentsVec.SetNumUninitialized(NumJoints);
		for (int32 JointIndex = 0; JointIndex < NumJoints; ++JointIndex)
		{
			JointParentsVec[JointIndex] = JointParents[JointIndex];
			if (JointParentsVec[JointIndex] < INDEX_NONE || JointParentsVec[JointIndex] >= JointIndex)
			{
				UE_LOGF(LogKimodo, Error, "Joint parent index is invalid or cyclic.");
				return false;
			}
		}

		if (GenLength < 2)
		{
			return true;
		}

		// End-effector pins for both hands and feet. Hint offsets match the original.
		TArray<Animation::FContactInfo> EndEffectorPins;
		EndEffectorPins.SetNum(4);
		EndEffectorPins[0].JointIndex = LeftHandIdx;
		EndEffectorPins[0].HintOffset = FVector3f(0.0f, 0.0f, -0.1f);
		EndEffectorPins[1].JointIndex = RightHandIdx;
		EndEffectorPins[1].HintOffset = FVector3f(0.0f, 0.0f, -0.1f);
		EndEffectorPins[2].JointIndex = LeftFootIdx;
		EndEffectorPins[2].HintOffset = FVector3f(0.0f, 0.0f, 0.1f);
		EndEffectorPins[3].JointIndex = RightFootIdx;
		EndEffectorPins[3].HintOffset = FVector3f(0.0f, 0.0f, 0.1f);

		for (int32 Index = 0; Index < 4; ++Index)
		{
			EndEffectorPins[Index].ContactMask.Reserve(GenLength);
		}
		for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
		{
			const float InverseFullPose = 1.0f - FullPoseMask[FrameIndex];
			EndEffectorPins[0].ContactMask.Add(InverseFullPose * LeftHandMask[FrameIndex]);
			EndEffectorPins[1].ContactMask.Add(InverseFullPose * RightHandMask[FrameIndex]);
			EndEffectorPins[2].ContactMask.Add(InverseFullPose * LeftFootMask[FrameIndex]);
			EndEffectorPins[3].ContactMask.Add(InverseFullPose * RightFootMask[FrameIndex]);
		}

		// Heel contacts for both feet, with the floor height taken from the T-pose.
		TArray<Animation::FContactInfo> ContactInfos;
		ContactInfos.SetNum(2);

		FVector3f FootTranslation = Animation::JointLocalToGlobal(JointParentsVec, RightFootIdx, DefaultPose).GetTranslation();
		ContactInfos[0].JointIndex = RightFootIdx;
		ContactInfos[0].HintOffset = FVector3f(0.0f, 0.0f, 0.1f);
		ContactInfos[0].MinHeight = FootTranslation.Y;

		FootTranslation = Animation::JointLocalToGlobal(JointParentsVec, LeftFootIdx, DefaultPose).GetTranslation();
		ContactInfos[1].JointIndex = LeftFootIdx;
		ContactInfos[1].HintOffset = FVector3f(0.0f, 0.0f, 0.1f);
		ContactInfos[1].MinHeight = FootTranslation.Y;

		TArray<float>& RContacts = ContactInfos[0].ContactMask;
		TArray<float>& LContacts = ContactInfos[1].ContactMask;
		RContacts.SetNum(GenLength);
		LContacts.SetNum(GenLength);
		for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
		{
			// Don't flag it as a contact if it's been masked.
			const bool bRightFootMasked = RightFootMask[FrameIndex] > 0.0f;
			const bool bLeftFootMasked = LeftFootMask[FrameIndex] > 0.0f;
			RContacts[FrameIndex] = bRightFootMasked ? 0.0f : Contacts[4 * FrameIndex + 2];
			LContacts[FrameIndex] = bLeftFootMasked ? 0.0f : Contacts[4 * FrameIndex + 0];

			// Flag the heel as a contact if the toe is a contact.
			RContacts[FrameIndex] = FMath::Min((bRightFootMasked ? 0.0f : Contacts[4 * FrameIndex + 3]) + RContacts[FrameIndex], 1.0f);
			LContacts[FrameIndex] = FMath::Min((bLeftFootMasked ? 0.0f : Contacts[4 * FrameIndex + 1]) + LContacts[FrameIndex], 1.0f);
		}

		// Toe contacts, only when both toes exist (a child joint of each foot).
		int32 LeftToeIdx = INDEX_NONE;
		int32 RightToeIdx = INDEX_NONE;
		for (int32 JointIndex = 0; JointIndex < NumJoints; ++JointIndex)
		{
			if (JointParentsVec[JointIndex] == LeftFootIdx)
			{
				LeftToeIdx = JointIndex;
			}
			if (JointParentsVec[JointIndex] == RightFootIdx)
			{
				RightToeIdx = JointIndex;
			}
		}

		if (LeftToeIdx != INDEX_NONE && RightToeIdx != INDEX_NONE)
		{
			// Each toe takes its floor height from its own T-pose position.
			const FVector3f RightToeTranslation = Animation::JointLocalToGlobal(JointParentsVec, RightToeIdx, DefaultPose).GetTranslation();
			const FVector3f LeftToeTranslation = Animation::JointLocalToGlobal(JointParentsVec, LeftToeIdx, DefaultPose).GetTranslation();

			ContactInfos.SetNum(4);
			ContactInfos[2].JointIndex = RightToeIdx;
			ContactInfos[2].ContactType = Animation::EIKType::OneBone;
			ContactInfos[2].MinHeight = RightToeTranslation.Y;

			ContactInfos[3].JointIndex = LeftToeIdx;
			ContactInfos[3].ContactType = Animation::EIKType::OneBone;
			ContactInfos[3].MinHeight = LeftToeTranslation.Y;

			TArray<float>& RToeContacts = ContactInfos[2].ContactMask;
			TArray<float>& LToeContacts = ContactInfos[3].ContactMask;
			RToeContacts.SetNum(GenLength);
			LToeContacts.SetNum(GenLength);
			for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
			{
				// Don't flag it as a contact if it's been masked.
				RToeContacts[FrameIndex] = RightFootMask[FrameIndex] > 0.0f ? 0.0f : Contacts[4 * FrameIndex + 3];
				LToeContacts[FrameIndex] = LeftFootMask[FrameIndex] > 0.0f ? 0.0f : Contacts[4 * FrameIndex + 1];
			}
		}

		// Load per-frame poses from the flat arrays. Quaternions arrive as wxyz and the
		// FQuat4f ctor takes (x, y, z, w), so read indices 1, 2, 3, 0.
		auto SetTransforms = [NumJoints, GenLength](TArray<TArray<FTransform3f>>& Poses, const float* RootSource, const float* RotationSource)
			{
				for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
				{
					Poses[FrameIndex][0].SetTranslation(FVector3f(
						StripNanInf(RootSource[3 * FrameIndex + 0]), StripNanInf(RootSource[3 * FrameIndex + 1]),
						StripNanInf(RootSource[3 * FrameIndex + 2])
					));
				}

				for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
				{
					for (int32 JointIndex = 0; JointIndex < NumJoints; ++JointIndex)
					{
						const int32 Base = 4 * (NumJoints * FrameIndex + JointIndex);
						FQuat4f Rotation(
							StripNanInf(RotationSource[Base + 1]),
							StripNanInf(RotationSource[Base + 2]),
							StripNanInf(RotationSource[Base + 3]),
							StripNanInf(RotationSource[Base + 0])
						);
						Rotation.Normalize();
						Poses[FrameIndex][JointIndex].SetRotation(Rotation);
					}
				}
			};

		TArray<TArray<FTransform3f>> PosesFixed;
		PosesFixed.Init(DefaultPose, GenLength);
		SetTransforms(PosesFixed, RootTranslations, JointRotations);

		TArray<TArray<FTransform3f>> PosesTarget;
		PosesTarget.Init(DefaultPose, GenLength);
		SetTransforms(PosesTarget, RootTranslationsTarget, JointRotationsTarget);

		TArray<float> FullPoseMaskVec;
		TArray<float> RootMaskVec;
		FullPoseMaskVec.SetNumUninitialized(GenLength);
		RootMaskVec.SetNumUninitialized(GenLength);
		FMemory::Memcpy(FullPoseMaskVec.GetData(), FullPoseMask, GenLength * sizeof(float));
		FMemory::Memcpy(RootMaskVec.GetData(), RootMask, GenLength * sizeof(float));

		Animation::CorrectMotion(
			PosesFixed, PosesTarget, FullPoseMaskVec, RootMaskVec, ContactInfos, EndEffectorPins, JointParentsVec, DefaultPose, ContactThreshold,
			RootMargin, bHasDoubleAnkleJoints
		);

		// Detailed pin misses require a hierarchy walk for each active frame and effector.
		if (UE_LOG_ACTIVE(LogKimodo, Verbose))
		{
			static const TCHAR* PinNames[] = {TEXT("LeftHand"), TEXT("RightHand"), TEXT("LeftFoot"), TEXT("RightFoot")};
			for (int32 PinIndex = 0; PinIndex < EndEffectorPins.Num(); ++PinIndex)
			{
				const Animation::FContactInfo& Pin = EndEffectorPins[PinIndex];
				for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
				{
					if (Pin.ContactMask[FrameIndex] <= 0.0f)
					{
						continue;
					}

					const FVector3f Target =
						Animation::JointLocalToGlobal(JointParentsVec, Pin.JointIndex, PosesTarget[FrameIndex]).GetTranslation();
					const FVector3f Achieved =
						Animation::JointLocalToGlobal(JointParentsVec, Pin.JointIndex, PosesFixed[FrameIndex]).GetTranslation();
					const float MissCentimeters = (Achieved - Target).Size() * 100.0f;

					UE_LOGF(LogKimodo, Verbose,
						"Effector pin '%ls' frame %d: target (%.3f, %.3f, %.3f) achieved (%.3f, %.3f, %.3f), miss %.1f cm.",
						PinNames[PinIndex], FrameIndex, Target.X, Target.Y, Target.Z, Achieved.X, Achieved.Y, Achieved.Z,
						MissCentimeters);
				}
			}
		}

		// Write the corrected root translations back. A degenerate basis or a singular solve can still produce a
		// NaN, so the results are sanitized the same way the inputs were.
		for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
		{
			const FVector3f Translation = PosesFixed[FrameIndex][0].GetTranslation();
			RootTranslations[3 * FrameIndex + 0] = StripNanInf(Translation.X);
			RootTranslations[3 * FrameIndex + 1] = StripNanInf(Translation.Y);
			RootTranslations[3 * FrameIndex + 2] = StripNanInf(Translation.Z);
		}

		// Write the corrected joint rotations back as wxyz. FQuat4f stores x, y, z, w, so
		// reorder to w, x, y, z to match the array.
		for (int32 FrameIndex = 0; FrameIndex < GenLength; ++FrameIndex)
		{
			for (int32 JointIndex = 0; JointIndex < NumJoints; ++JointIndex)
			{
				const FQuat4f Corrected = PosesFixed[FrameIndex][JointIndex].GetRotation();
				// Normalize collapses an all-zero quaternion to identity, so a fully stripped rotation stays valid.
				FQuat4f Rotation(
					StripNanInf(Corrected.X), StripNanInf(Corrected.Y), StripNanInf(Corrected.Z), StripNanInf(Corrected.W));
				Rotation.Normalize();

				const int32 Base = 4 * (NumJoints * FrameIndex + JointIndex);
				// Output is wxyz. Use accessors so this does not depend on byte layout.
				JointRotations[Base + 0] = Rotation.W;
				JointRotations[Base + 1] = Rotation.X;
				JointRotations[Base + 2] = Rotation.Y;
				JointRotations[Base + 3] = Rotation.Z;
			}
		}
		return true;
	}
} // namespace UE::Kimodo::KimodoMotionCorrection
