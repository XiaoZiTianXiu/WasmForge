// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

struct FInvertiblePointSlopeFunction
{
	FInvertiblePointSlopeFunction(FVector2f Point, float Slope);

	float SolveForY(float X) const;
	float SolveForX(float Y) const;

	FVector2f Point;
	float Slope;
};

class FInvertiblePiecewiseLinearFunction
{
public:
	FInvertiblePiecewiseLinearFunction();

	// construct using a list of fixed points that will be interpolated between
	explicit FInvertiblePiecewiseLinearFunction(const TArray<FVector2f>& FixedPoints);

	float SolveForY(float X) const;
	float SolveForX(float Y) const;

private:
	using SubFunction = FInvertiblePointSlopeFunction;
	const SubFunction& FindSubFunctionAtX(float X) const;
	const SubFunction& FindSubFunctionAtY(float Y) const;

	TArray<SubFunction> SubFunctions;
};
