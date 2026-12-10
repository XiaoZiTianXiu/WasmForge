// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Math/Transform.h"
#include "KimodoMotionCorrection.h"

namespace UE::Kimodo::Tests
{
	// Thirteen body joints plus one toe per foot. The toes give each foot a child joint, which is what
	// CorrectMotion requires before it builds the toe contact constraints at all.
	struct FCorrectionTestData
	{
		static constexpr int32 LeftHandIndex = 3;
		static constexpr int32 RightHandIndex = 6;
		static constexpr int32 LeftFootIndex = 9;
		static constexpr int32 RightFootIndex = 12;
		static constexpr int32 LeftToeIndex = 13;
		static constexpr int32 RightToeIndex = 14;

		// Reference height of each toe above the origin, summed down its chain from the root. The two sides
		// differ so a toe pulled to the other foot's floor height is measurably wrong.
		static constexpr float LeftToeReferenceHeight = 1.9f;
		static constexpr float RightToeReferenceHeight = 1.7f;

		TArray<int32> Parents = { INDEX_NONE, 0, 1, 2, 0, 4, 5, 0, 7, 8, 0, 10, 11, LeftFootIndex, RightFootIndex };
		TArray<float> Arrays[13];

		explicit FCorrectionTestData(int32 NumFrames)
		{
			Arrays[0].Init(0.0f, NumFrames * 3);
			Arrays[1].Init(0.0f, NumFrames * Parents.Num() * 4);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				Arrays[0][FrameIndex * 3] = FrameIndex * 0.1f;
				Arrays[0][FrameIndex * 3 + 1] = 1.0f;
				for (int32 BoneIndex = 0; BoneIndex < Parents.Num(); ++BoneIndex)
				{
					Arrays[1][(FrameIndex * Parents.Num() + BoneIndex) * 4] = 1.0f;
				}
			}
			Arrays[2] = Arrays[0];
			Arrays[3] = Arrays[1];
			for (int32 ArrayIndex = 4; ArrayIndex <= 9; ++ArrayIndex)
			{
				Arrays[ArrayIndex].Init(0.0f, NumFrames);
			}
			Arrays[10].Init(0.0f, NumFrames * 4);
			Arrays[11].Init(0.0f, Parents.Num() * 3);
			Arrays[12].Init(0.0f, Parents.Num() * 4);
			for (int32 BoneIndex = 0; BoneIndex < Parents.Num(); ++BoneIndex)
			{
				Arrays[11][BoneIndex * 3 + 1] = BoneIndex == 0 ? 1.0f : 0.2f;
				Arrays[12][BoneIndex * 4 + 3] = 1.0f;
			}

			// Each toe sits forward of its ankle so the iterative floor projection in the one bone contact
			// solver has a lateral component to work with instead of a vertical fixed point.
			Arrays[11][LeftToeIndex * 3 + 1] = 0.3f;
			Arrays[11][LeftToeIndex * 3 + 2] = 0.4f;
			Arrays[11][RightToeIndex * 3 + 1] = 0.1f;
			Arrays[11][RightToeIndex * 3 + 2] = 0.2f;
		}

		// Rebuilds one frame of the pose from the flat arrays the way CorrectMotion reads and writes them.
		// Joint translations come from the reference pose and only the root translation is animated.
		TArray<FTransform3f> BuildPose(int32 FrameIndex) const
		{
			const int32 NumJoints = Parents.Num();
			TArray<FTransform3f> Pose;
			Pose.Init(FTransform3f::Identity, NumJoints);
			for (int32 JointIndex = 0; JointIndex < NumJoints; ++JointIndex)
			{
				// Rotations are stored wxyz and the FQuat4f constructor takes xyzw.
				const int32 RotationBase = 4 * (NumJoints * FrameIndex + JointIndex);
				FQuat4f Rotation(
					Arrays[1][RotationBase + 1], Arrays[1][RotationBase + 2], Arrays[1][RotationBase + 3], Arrays[1][RotationBase + 0]);
				Rotation.Normalize();
				Pose[JointIndex].SetRotation(Rotation);
				Pose[JointIndex].SetTranslation(FVector3f(
					Arrays[11][JointIndex * 3 + 0], Arrays[11][JointIndex * 3 + 1], Arrays[11][JointIndex * 3 + 2]));
			}
			Pose[0].SetTranslation(
				FVector3f(Arrays[0][FrameIndex * 3 + 0], Arrays[0][FrameIndex * 3 + 1], Arrays[0][FrameIndex * 3 + 2]));
			return Pose;
		}

		bool Correct()
		{
			return KimodoMotionCorrection::CorrectMotion(
				Arrays[0].GetData(), Arrays[0].Num(), Arrays[1].GetData(), Arrays[1].Num(),
				Arrays[2].GetData(), Arrays[2].Num(), Arrays[3].GetData(), Arrays[3].Num(),
				Arrays[4].GetData(), Arrays[5].GetData(), Arrays[6].GetData(), Arrays[7].GetData(),
				Arrays[8].GetData(), Arrays[9].GetData(), Arrays[4].Num(), Arrays[10].GetData(), Arrays[10].Num(),
				Parents.GetData(), Parents.Num(), Arrays[11].GetData(), Arrays[11].Num(),
				Arrays[12].GetData(), Arrays[12].Num(), LeftHandIndex, RightHandIndex, LeftFootIndex, RightFootIndex, 0.5f, 0.02f, false);
		}
	};
}

#endif
