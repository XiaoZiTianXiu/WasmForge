// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

struct FReferenceSkeleton;

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineCoordinatePolicy;

	// Shared bone math for the Python bridges. All matrix arrays are frame major, sized
	// NumFrames * NumBones and indexed [FrameIndex * NumBones + BoneIndex].
	struct FAnimGenOfflineBoneMath
	{
		static constexpr int32 NumFloatsPerPos = 3;
		static constexpr int32 NumFloatsPerRot = 4;

		// Bone major position xyz and rotation xyzw to per frame local matrices. Translations are
		// multiplied by UnitScale (model units to UE centimeters).
		static UE_API void BuildLocalMatrices(int32 NumFrames, int32 NumBones,
		                                      const TArray<float>& PositionValues, const TArray<float>& RotationValues,
		                                      float UnitScale, TArray<FMatrix>& OutLocalMatrices);

		// OutParentIndices[BoneIndex] = parent index within BoneNames, or INDEX_NONE for a root.
		// A bone missing from the reference skeleton is treated as a root and ensures.
		static UE_API void BuildParents(const FReferenceSkeleton& RefSkeleton,
		                                const TArray<FName>& BoneNames, TArray<int32>& OutParentIndices);

		// Forward kinematics. Iterating bone outer is safe because a parent index is always lower
		// than its child, so a parent is fully written before its children.
		static UE_API void BuildWorldMatrices(int32 NumFrames, const TArray<FMatrix>& LocalMatrices,
		                                      const TArray<int32>& ParentIndices, TArray<FMatrix>& OutWorldMatrices);

		// Inverse of the forward kinematics: recover local matrices from world matrices.
		static UE_API void CalculateLocalFromWorld(int32 NumFrames, int32 NumBones,
		                                           const TArray<int32>& ParentIndices, const TArray<FMatrix>& WorldMatrices,
		                                           TArray<FMatrix>& OutLocalMatrices);

		// Convert each world matrix from model space to UE space and zero the root rotation.
		// bRootByParentNone picks the root test: parent == INDEX_NONE (true) or BoneIndex == 0 (false).
		static UE_API void ConvertWorldCoordinateSystem(int32 NumFrames, int32 NumBones,
		                                                const TArray<int32>& ParentIndices, const FAnimGenOfflineCoordinatePolicy& Policy,
		                                                bool bRootByParentNone, TArray<FMatrix>& Matrices);
	};
}

#undef UE_API
