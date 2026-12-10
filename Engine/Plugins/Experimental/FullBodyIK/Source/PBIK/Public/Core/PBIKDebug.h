// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector.h"

struct FPBIKSolver;

namespace PBIK
{
	struct FDebugLine
	{
		FVector A;
		FVector B;

		FDebugLine(const FVector& InA, const FVector& InB)
		{
			A = InA;
			B = InB;
		}
	};

	struct FDebugDraw
	{
		FPBIKSolver* Solver;

		void GetDebugLinesForBodies(TArray<FDebugLine>& OutLines);
	};
}
