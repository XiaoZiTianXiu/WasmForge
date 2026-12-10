// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineBoneMath.h"
#include "AnimGenOfflineCoordinatePolicy.h"
#include "AnimGenOfflineLog.h"
#include "ReferenceSkeleton.h"

namespace UE::AnimGenOffline
{
	void FAnimGenOfflineBoneMath::BuildLocalMatrices(int32 NumFrames, int32 NumBones,
	                                                 const TArray<float>& PositionValues, const TArray<float>& RotationValues,
	                                                 float UnitScale, TArray<FMatrix>& OutLocalMatrices)
	{
		const int32 ExpectedPositionCount = NumFrames * NumBones * NumFloatsPerPos;
		const int32 ExpectedRotationCount = NumFrames * NumBones * NumFloatsPerRot;
		if (NumFrames <= 0 || NumBones <= 0
			|| PositionValues.Num() != ExpectedPositionCount || RotationValues.Num() != ExpectedRotationCount)
		{
			AnimGenOfflineLog(ELogVerbosity::Error,
				TEXT("BuildLocalMatrices received %d frames and %d bones with %d position and %d rotation floats, expected %d and %d."),
				NumFrames, NumBones, PositionValues.Num(), RotationValues.Num(), ExpectedPositionCount, ExpectedRotationCount);

			OutLocalMatrices.Reset();
			return;
		}

		OutLocalMatrices.SetNum(NumBones * NumFrames);

		// Iterate bone outer then frame inner so the per bone view is hoisted and reads stay sequential.
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const TConstArrayView<float> BonePositionValuesForAllFrames(
				&PositionValues[BoneIndex * NumFrames * NumFloatsPerPos],
				NumFrames * NumFloatsPerPos);

			const TConstArrayView<float> BoneRotationValuesForAllFrames(
				&RotationValues[BoneIndex * NumFrames * NumFloatsPerRot],
				NumFrames * NumFloatsPerRot);

			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				// Extract the position of the current bone at the current frame, scaled to UE units.
				const int32 BonePositionValuesOffset = FrameIndex * NumFloatsPerPos;
				const FVector Position(
					BonePositionValuesForAllFrames[BonePositionValuesOffset] * UnitScale,
					BonePositionValuesForAllFrames[BonePositionValuesOffset + 1] * UnitScale,
					BonePositionValuesForAllFrames[BonePositionValuesOffset + 2] * UnitScale);

				// Extract the rotation quaternion of the current bone at the current frame (xyzw).
				const int32 BoneRotationValuesOffset = FrameIndex * NumFloatsPerRot;
				FQuat Rotation(
					BoneRotationValuesForAllFrames[BoneRotationValuesOffset],
					BoneRotationValuesForAllFrames[BoneRotationValuesOffset + 1],
					BoneRotationValuesForAllFrames[BoneRotationValuesOffset + 2],
					BoneRotationValuesForAllFrames[BoneRotationValuesOffset + 3]);

				Rotation.Normalize();

				const int32 MatrixIndex = FrameIndex * NumBones + BoneIndex;
				OutLocalMatrices[MatrixIndex] = Rotation.ToMatrix();
				OutLocalMatrices[MatrixIndex].SetOrigin(Position);
			}
		}
	}

	void FAnimGenOfflineBoneMath::BuildParents(const FReferenceSkeleton& RefSkeleton,
	                                           const TArray<FName>& BoneNames, TArray<int32>& OutParentIndices)
	{
		const int32 NumBones = BoneNames.Num();
		OutParentIndices.SetNum(NumBones);

		// Resolve every parent through a single lookup table instead of a linear scan per bone.
		TMap<FName, int32> BoneNameToIndex;
		BoneNameToIndex.Reserve(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			BoneNameToIndex.FindOrAdd(BoneNames[BoneIndex], BoneIndex);
		}

		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const FName BoneName = BoneNames[BoneIndex];
			const int32 RefBoneIndex = RefSkeleton.FindBoneIndex(BoneName);
			if (!ensure(RefBoneIndex != INDEX_NONE))
			{
				AnimGenOfflineLog(ELogVerbosity::Error,
					TEXT("Bone '%s' from the generated data was not found in the reference skeleton. Treating it as parentless."),
					*BoneName.ToString());

				// Treat as a root so downstream FK leaves it in local space rather than reading a bad index.
				OutParentIndices[BoneIndex] = INDEX_NONE;
				continue;
			}
			const int32 RefBoneParentIndex = RefSkeleton.GetParentIndex(RefBoneIndex);

			if (RefBoneParentIndex != INDEX_NONE)
			{
				const FName ParentBoneName = RefSkeleton.GetBoneName(RefBoneParentIndex);
				const int32* FoundParentIndex = BoneNameToIndex.Find(ParentBoneName);
				OutParentIndices[BoneIndex] = FoundParentIndex ? *FoundParentIndex : INDEX_NONE;
				if (OutParentIndices[BoneIndex] == INDEX_NONE)
				{
					AnimGenOfflineLog(ELogVerbosity::Warning,
						TEXT("Bone '%s' has parent '%s' but it cannot be found inside the bone names list."),
						*BoneName.ToString(),
						*ParentBoneName.ToString());
				}
				else
				{
					// Make sure the parent comes before this child node.
					check(OutParentIndices[BoneIndex] < BoneIndex);
				}
			}
			else
			{
				OutParentIndices[BoneIndex] = INDEX_NONE;
			}
		}
	}

	void FAnimGenOfflineBoneMath::BuildWorldMatrices(int32 NumFrames, const TArray<FMatrix>& LocalMatrices,
	                                                 const TArray<int32>& ParentIndices, TArray<FMatrix>& OutWorldMatrices)
	{
		const int32 NumBones = ParentIndices.Num();
		OutWorldMatrices.SetNum(NumBones * NumFrames);

		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 ParentIndex = ParentIndices[BoneIndex];
			if (ParentIndex != INDEX_NONE)
			{
				for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
				{
					const int32 MatrixIndex = FrameIndex * NumBones + BoneIndex;
					const int32 ParentMatrixIndex = FrameIndex * NumBones + ParentIndex;
					OutWorldMatrices[MatrixIndex] = LocalMatrices[MatrixIndex] * OutWorldMatrices[ParentMatrixIndex];
				}
			}
			else
			{
				for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
				{
					const int32 MatrixIndex = FrameIndex * NumBones + BoneIndex;
					OutWorldMatrices[MatrixIndex] = LocalMatrices[MatrixIndex];
				}
			}
		}
	}

	void FAnimGenOfflineBoneMath::CalculateLocalFromWorld(int32 NumFrames, int32 NumBones,
	                                                      const TArray<int32>& ParentIndices, const TArray<FMatrix>& WorldMatrices,
	                                                      TArray<FMatrix>& OutLocalMatrices)
	{
		check(WorldMatrices.Num() == NumBones * NumFrames);
		check(OutLocalMatrices.Num() == NumBones * NumFrames);
		check(ParentIndices.Num() == NumBones);

		// Mark the bones that act as a parent so each world inverse is computed once per frame,
		// instead of once per child bone.
		TBitArray<> IsParent(false, NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 ParentIndex = ParentIndices[BoneIndex];
			if (ParentIndex != INDEX_NONE)
			{
				IsParent[ParentIndex] = true;
			}
		}

		TArray<FMatrix> InverseWorldMatrices;
		InverseWorldMatrices.SetNumUninitialized(NumBones);

		// Frame outer matches the frame major matrix layout, so both passes walk memory sequentially.
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const int32 FrameOffset = FrameIndex * NumBones;
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				if (IsParent[BoneIndex])
				{
					InverseWorldMatrices[BoneIndex] = WorldMatrices[FrameOffset + BoneIndex].Inverse();
				}
			}

			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				const int32 MatrixIndex = FrameOffset + BoneIndex;
				const int32 ParentIndex = ParentIndices[BoneIndex];
				OutLocalMatrices[MatrixIndex] = (ParentIndex != INDEX_NONE)
					? WorldMatrices[MatrixIndex] * InverseWorldMatrices[ParentIndex]
					: WorldMatrices[MatrixIndex];
			}
		}
	}

	void FAnimGenOfflineBoneMath::ConvertWorldCoordinateSystem(int32 NumFrames, int32 NumBones,
	                                                           const TArray<int32>& ParentIndices, const FAnimGenOfflineCoordinatePolicy& Policy,
	                                                           bool bRootByParentNone, TArray<FMatrix>& Matrices)
	{
		check(Matrices.Num() == NumBones * NumFrames);

		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				const int32 MatrixIndex = FrameIndex * NumBones + BoneIndex;
				Matrices[MatrixIndex] = Policy.ModelToUnreal(Matrices[MatrixIndex]);

				// Remove rotation on the root. A USkeleton reference skeleton is single root, but the
				// Python bone order may not put it at index 0, so the caller selects the test.
				const bool bIsRoot = bRootByParentNone ? (ParentIndices[BoneIndex] == INDEX_NONE) : (BoneIndex == 0);
				if (bIsRoot)
				{
					const FVector Position = Matrices[MatrixIndex].GetOrigin();
					Matrices[MatrixIndex].SetIdentity();
					Matrices[MatrixIndex].SetOrigin(Position);
				}
			}
		}
	}
}
