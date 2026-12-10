// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCoordinatePolicy.h"

namespace UE::AnimGenOffline
{
	namespace
	{
		// Swap Y and Z.
		const FMatrix SwapYZMatrix(
			FVector(1, 0, 0),
			FVector(0, 0, 1),
			FVector(0, 1, 0),
			FVector::ZeroVector);

		// Negate Y.
		const FMatrix NegateYMatrix = FScaleMatrix(FVector(1.0f, -1.0f, 1.0f));
	}

	FAnimGenOfflineCoordinatePolicy MakeNegateYSwapYZPolicy()
	{
		// Model to UE is NegateY * M * SwapYZ. The inverse swaps the operand order.
		FAnimGenOfflineCoordinatePolicy Policy;
		Policy.PreMatrix = NegateYMatrix;
		Policy.PostMatrix = SwapYZMatrix;
		Policy.InversePreMatrix = SwapYZMatrix;
		Policy.InversePostMatrix = NegateYMatrix;
		Policy.ModelToUnrealScale = 1.0f;
		Policy.TrajectoryQuatOrder = EAnimGenOfflineQuatOrder::WXYZ;
		return Policy;
	}

	FAnimGenOfflineCoordinatePolicy MakeBasisSwapMetersPolicy()
	{
		// The Y/Z swap is its own inverse, so both directions use the same similarity transform.
		FAnimGenOfflineCoordinatePolicy Policy;
		Policy.PreMatrix = SwapYZMatrix;
		Policy.PostMatrix = SwapYZMatrix;
		Policy.InversePreMatrix = SwapYZMatrix;
		Policy.InversePostMatrix = SwapYZMatrix;
		Policy.ModelToUnrealScale = 100.0f;
		Policy.TrajectoryQuatOrder = EAnimGenOfflineQuatOrder::WXYZ;
		return Policy;
	}

}
