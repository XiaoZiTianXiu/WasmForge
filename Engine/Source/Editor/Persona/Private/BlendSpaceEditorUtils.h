// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/BlendSpace.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"

namespace BlendSpaceEditorUtils
{
	/** The analysis function an axis without sample analysis holds */
	inline const FString NoAnalysisFunction(TEXT("None"));

	inline bool HasAnalysisFunction(const UAnalysisProperties* AnalysisProperties)
	{
		return AnalysisProperties && !AnalysisProperties->Function.IsEmpty() && AnalysisProperties->Function != NoAnalysisFunction;
	}

	/** The nearest grid point on every axis that snaps to its grid, or on every axis when the blend space interpolates on its grid. */
	inline FVector GetSnappedSampleValue(const UBlendSpace& BlendSpace, const FVector& SampleValue)
	{
		FVector GridPoint = SampleValue;
		const int32 NumShownAxes = BlendSpace.GetNumAxes();
		for (int32 Axis = 0; Axis < NumShownAxes; ++Axis)
		{
			const FBlendParameter& Parameter = BlendSpace.GetBlendParameter(Axis);
			const float GridSize = Parameter.GetGridSize();
			if ((BlendSpace.bInterpolateUsingGrid || Parameter.bSnapToGrid) && FMath::IsFinite(GridSize) && GridSize > 0.0f)
			{
				// The point as UBlendSpace::GetGridPosition computes it, in double; a float grid size misses the far end
				const double Range = static_cast<double>(Parameter.Max) - Parameter.Min;
				const double Steps = FMath::RoundToDouble((SampleValue[Axis] - Parameter.Min) * Parameter.GridNum / Range);
				GridPoint[Axis] = FMath::Clamp(Parameter.Min + (Steps * Range / Parameter.GridNum), static_cast<double>(Parameter.Min), static_cast<double>(Parameter.Max));
			}
		}

		return GridPoint;
	}

	/** The axis widened by whole grid steps until it holds Value, as far as the grid cap allows. */
	inline FBlendParameter GetParameterGrownToFit(const FBlendParameter& Parameter, const double Value)
	{
		FBlendParameter Grown = Parameter;
		const float GridStep = Parameter.GetGridSize();
		if (!FMath::IsFinite(Value) || !FMath::IsFinite(GridStep) || GridStep <= 0.0f)
		{
			return Grown;
		}

		while (Value > Grown.Max && Grown.GridNum < FBlendParameter::MaxGridNum)
		{
			Grown.Max += GridStep;
			++Grown.GridNum;
		}

		while (Value < Grown.Min && Grown.GridNum < FBlendParameter::MaxGridNum)
		{
			Grown.Min -= GridStep;
			++Grown.GridNum;
		}

		return Grown;
	}
}
