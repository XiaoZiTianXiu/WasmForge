// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

class FHairCardGenNaturalCubicSplines
{
private:
    struct SplineData
    {
        double Knot;
        double Coefficients[4];
    };

    TArray<SplineData> Splines;
    TArray<int> Bins;
    float LowerBound;
    float UpperBound;
    float BinInterval;

private:
    void MakeSpline(const TArray<float>& Knots, const TArray<float>& Values);
    void MakeBins();
    SplineData const& FindSpline(float t) const;
    void SolveTridiagonalSystem(TArray<float>& Lower, TArray<float>& Diag, TArray<float>& Upper, TArray<float>& RHS);

public:
	FHairCardGenNaturalCubicSplines(const TArray<float>& Knots, const TArray<float>& Values);
    float operator()(float t) const;
};