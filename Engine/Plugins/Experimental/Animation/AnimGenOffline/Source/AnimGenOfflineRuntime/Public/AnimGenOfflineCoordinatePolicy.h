// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

namespace UE::AnimGenOffline
{
	// Float layout of a trajectory orientation the Python side expects.
	enum class EAnimGenOfflineQuatOrder : uint8
	{
		WXYZ,
		XYZW
	};

	// Describes how a model's data frame relates to UE: the basis change, its inverse, a unit
	// scale, and the trajectory quaternion order. Lets the shared bridge code stay per model.
	struct FAnimGenOfflineCoordinatePolicy
	{
		// Model to UE basis change, applied as Pre * M * Post.
		FMatrix PreMatrix = FMatrix::Identity;
		FMatrix PostMatrix = FMatrix::Identity;

		// UE to model basis change, applied as InversePre * M * InversePost.
		FMatrix InversePreMatrix = FMatrix::Identity;
		FMatrix InversePostMatrix = FMatrix::Identity;

		// Multiply model translations by this to get UE centimeters. Divide for the reverse.
		float ModelToUnrealScale = 1.0f;

		// Trajectory orientation float order the Python side reads.
		EAnimGenOfflineQuatOrder TrajectoryQuatOrder = EAnimGenOfflineQuatOrder::WXYZ;

		// Convert a model space matrix to UE space. Applies the basis change only, so the caller
		// still has to apply ModelToUnrealScale to any translation.
		FMatrix ModelToUnreal(const FMatrix& In) const
		{
			return PreMatrix * In * PostMatrix;
		}

		// Convert a UE space matrix to model space. Applies the basis change only, so the caller
		// still has to divide any translation by ModelToUnrealScale.
		FMatrix UnrealToModel(const FMatrix& In) const
		{
			return InversePreMatrix * In * InversePostMatrix;
		}
	};

	// Negate Y then swap Y and Z, with the matching inverse.
	UE_API FAnimGenOfflineCoordinatePolicy MakeNegateYSwapYZPolicy();

	// Self inverse Y/Z basis swap with meters to centimeters scaling, for a Y up model that works in meters.
	UE_API FAnimGenOfflineCoordinatePolicy MakeBasisSwapMetersPolicy();
}

#undef UE_API
