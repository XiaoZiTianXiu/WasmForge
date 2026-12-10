// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Models/CurveTimeOffsetTweenModel.h"

#include "SCurveEditorView.h"
#include "Algo/BinarySearch.h"
#include "Containers/ArrayView.h"
#include "CurveModel.h"
#include "Math/CurveBlending.h"
#include "Math/KeyBlendingFunctions.h"

namespace UE::TweeningUtilsEditor
{
namespace TimeOffsetDetail
{
/** Fraction of the surrounding key spacing used as the finite difference step when sampling the original curve's slope. */
constexpr double TangentSampleFraction = 0.05;
/** Relative difference between the two one-sided slopes above which the offset key is considered to have a broken tangent. */
constexpr double BrokenTangentTolerance = 0.01;

/**
 * @param bInArriving Whether to sample the slope the curve arrives at InX with, as opposed to the one it leaves with.
 * @return The slope of InOriginalCurve at InX, in curve space, or 0 if it could not be sampled.
 */
static double SampleSlope(
	const IBufferedCurveModel& InOriginalCurve, TConstArrayView<FVector2d> InOriginalKeyPositions, double InX, bool bInArriving
	)
{
	const int32 NumKeys = InOriginalKeyPositions.Num();
	if (NumKeys < 2)
	{
		return 0.0;
	}

	// Arriving looks at the interval ending at InX and leaving at the one starting at it, so a key that InX lands exactly
	// on keeps its broken tangent. Anywhere else both sides resolve to the same interval and agree.
	const int32 IntervalEndIndex = bInArriving
		? Algo::LowerBoundBy(InOriginalKeyPositions, InX, &FVector2d::X)
		: Algo::UpperBoundBy(InOriginalKeyPositions, InX, &FVector2d::X);
	const int32 IntervalStartIndex = IntervalEndIndex - 1;
	const bool bIsInsideCurve = InOriginalKeyPositions.IsValidIndex(IntervalStartIndex) && InOriginalKeyPositions.IsValidIndex(IntervalEndIndex);

	// Scaling the step to the surrounding key spacing keeps it meaningful for both dense and sparse curves. Outside the
	// curve there is no enclosing interval, so the average spacing is the best available guess.
	const double AverageSpacing = (InOriginalKeyPositions.Last().X - InOriginalKeyPositions[0].X) / (NumKeys - 1);
	const double IntervalLength = bIsInsideCurve
		? InOriginalKeyPositions[IntervalEndIndex].X - InOriginalKeyPositions[IntervalStartIndex].X
		: AverageSpacing;
	const double Step = IntervalLength * TangentSampleFraction;
	if (FMath::IsNearlyZero(Step))
	{
		return 0.0;
	}

	// Staying within the enclosing interval avoids differentiating across the derivative discontinuities that sit on keys,
	// e.g. broken tangents or a constant key.
	double Left = InX - Step;
	double Right = InX + Step;
	if (bIsInsideCurve)
	{
		Left = FMath::Max(Left, InOriginalKeyPositions[IntervalStartIndex].X);
		Right = FMath::Min(Right, InOriginalKeyPositions[IntervalEndIndex].X);
	}

	double LeftValue = 0.0;
	double RightValue = 0.0;
	if (FMath::IsNearlyZero(Right - Left)
		|| !InOriginalCurve.Evaluate(Left, LeftValue)
		|| !InOriginalCurve.Evaluate(Right, RightValue))
	{
		return 0.0;
	}
	return (RightValue - LeftValue) / (Right - Left);
}
}

FCurveTimeOffsetTweenModel::FCurveTimeOffsetTweenModel(TAttribute<TWeakPtr<FCurveEditor>> InWeakCurveEditor)
	: WeakCurveEditor(MoveTemp(InWeakCurveEditor))
{}

void FCurveTimeOffsetTweenModel::StartBlendOperation()
{
	const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Get().Pin();
	ContiguousKeySelection = CurveEditor ? FContiguousKeyMapping(*CurveEditor) : FContiguousKeyMapping{};

	OriginalBlendedCurves.Empty(OriginalBlendedCurves.Num());
	OriginalKeyAttributes.Empty(OriginalKeyAttributes.Num());
	for (const TPair<FCurveModelID, FContiguousKeyMapping::FContiguousKeysArray>& Pair : ContiguousKeySelection.KeyMap)
	{
		if (Pair.Value.KeysArray.IsEmpty())
		{
			continue;
		}

		const FCurveModelID CurveId = Pair.Key;
		const FCurveModel* Curve = CurveEditor->FindCurve(CurveId);

		// The curve model may not support CreateBufferedCurveCopy. In that case, it won't be blended. Too bad for it.
		TUniquePtr<IBufferedCurveModel> BufferCurveCopy = Curve ? Curve->CreateBufferedCurveCopy() : nullptr;
		if (!BufferCurveCopy)
		{
			continue;
		}
		OriginalBlendedCurves.Add(CurveId, MoveTemp(BufferCurveCopy));

		TArray<FKeyAttributes>& Attributes = OriginalKeyAttributes.Add(CurveId);
		Attributes.SetNum(Pair.Value.AllKeyHandles.Num());

		if (Curve)
		{
			Curve->GetKeyAttributesExcludingAutoComputed(Pair.Value.AllKeyHandles, Attributes);
		}
	}
}

void FCurveTimeOffsetTweenModel::StopBlendOperation()
{
	ContiguousKeySelection.KeyMap.Empty(ContiguousKeySelection.KeyMap.Num());
	OriginalBlendedCurves.Empty(OriginalBlendedCurves.Num());
	OriginalKeyAttributes.Empty(OriginalKeyAttributes.Num());
}

void FCurveTimeOffsetTweenModel::BlendValues(float InNormalizedValue)
{
	const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Get().Pin();
	if (!CurveEditor)
	{
		return;
	}

	const float ScaledBlendValue = ScaleBlendValue(InNormalizedValue);
	TweeningUtilsEditor::BlendCurves_BySingleKey(*CurveEditor, ContiguousKeySelection,
		[this, ScaledBlendValue](
			const FCurveModelID& CurveId,
			const FContiguousKeyMapping::FContiguousKeysArray& AllBlendedKeys, const FContiguousKeys& CurrentBlendRange,
			int32 Index
		)
	{
		const FVector2d& CurrentKey = AllBlendedKeys.GetCurrent(CurrentBlendRange, Index);

		const double FallbackValue = CurrentKey.Y;
		const TUniquePtr<IBufferedCurveModel>* OriginalCurve = OriginalBlendedCurves.Find(CurveId);
		if (!OriginalCurve)
		{
			return FallbackValue;
		}

		const auto Evaluate = [&FallbackValue, &OriginalCurve](double X)
		{
			// Though it shouldn't fail normally, Evaluate can theoretically fail, in which case it does not write to OutputValue.
			// So, init OutputValue to a defined value.
			double OutputValue = FallbackValue;
			OriginalCurve->Get()->Evaluate(X, OutputValue);
			return OutputValue;
		};

		return TweeningUtils::Blend_OffsetTime(ScaledBlendValue, CurrentKey,
			AllBlendedKeys.GetFirstInBlendRange(CurrentBlendRange), AllBlendedKeys.GetLastInBlendRange(CurrentBlendRange),
			Evaluate
			);
	});

	// Must run after the positions: setting them is what invalidates the auto computed tangents we are about to replace.
	OffsetTangents(*CurveEditor, ScaledBlendValue);
}

bool FCurveTimeOffsetTweenModel::HasBlendTarget() const
{
	return !OriginalBlendedCurves.IsEmpty();
}

void FCurveTimeOffsetTweenModel::OffsetTangents(const FCurveEditor& InCurveEditor, double InBlendValue)
{
	TArray<FKeyHandle> KeyHandles;
	TArray<FKeyAttributes> KeyAttributes;
	for (const TPair<FCurveModelID, FContiguousKeyMapping::FContiguousKeysArray>& Pair : ContiguousKeySelection.KeyMap)
	{
		FCurveModel* Curve = InCurveEditor.FindCurve(Pair.Key);
		const TUniquePtr<IBufferedCurveModel>* OriginalCurve = OriginalBlendedCurves.Find(Pair.Key);
		const TArray<FKeyAttributes>* OriginalAttributes = OriginalKeyAttributes.Find(Pair.Key);
		if (!Curve || !OriginalCurve || !OriginalAttributes)
		{
			continue;
		}

		const FContiguousKeyMapping::FContiguousKeysArray& BlendedKeys = Pair.Value;
		for (const FContiguousKeys& BlendRange : BlendedKeys.KeysArray)
		{
			// Same shift as Blend_OffsetTime applies to the values.
			const double Period = BlendedKeys.GetLastInBlendRange(BlendRange).X - BlendedKeys.GetFirstInBlendRange(BlendRange).X;
			const double ShiftAmount = Period * InBlendValue;

			KeyHandles.Reset(BlendRange.Indices.Num());
			KeyAttributes.Reset(BlendRange.Indices.Num());
			for (const int32 KeyIndex : BlendRange.Indices)
			{
				if (!OriginalAttributes->IsValidIndex(KeyIndex))
				{
					continue;
				}

				FKeyAttributes Attributes = (*OriginalAttributes)[KeyIndex];
				// A zero blend value restores the original attributes, mirroring how Blend_OffsetTime leaves the values alone.
				// Anything but a cubic key has no tangent to shift.
				const bool bIsCubic = Attributes.HasInterpMode() && Attributes.GetInterpMode() == RCIM_Cubic;
				if (bIsCubic && !FMath::IsNearlyZero(InBlendValue))
				{
					const double ShiftedX = BlendedKeys.AllKeyPositions[KeyIndex].X - ShiftAmount;
					const double ArriveTangent = TimeOffsetDetail::SampleSlope(
						**OriginalCurve, BlendedKeys.AllKeyPositions, ShiftedX, /*bInArriving*/ true
						);
					const double LeaveTangent = TimeOffsetDetail::SampleSlope(
						**OriginalCurve, BlendedKeys.AllKeyPositions, ShiftedX, /*bInArriving*/ false
						);

					const double TangentScale = FMath::Max3(FMath::Abs(ArriveTangent), FMath::Abs(LeaveTangent), 1.0);
					const bool bIsBroken = FMath::Abs(ArriveTangent - LeaveTangent) > TangentScale * TimeOffsetDetail::BrokenTangentTolerance;

					// The weights describe the tangents we are replacing; the default unweighted cubic is what reproduces
					// the sampled slopes.
					Attributes.SetTangentWeightMode(RCTWM_WeightedNone);
					Attributes.UnsetArriveTangentWeight();
					Attributes.UnsetLeaveTangentWeight();
					Attributes.SetTangentMode(bIsBroken ? RCTM_Break : RCTM_User);
					Attributes.SetArriveTangent(static_cast<float>(ArriveTangent));
					Attributes.SetLeaveTangent(static_cast<float>(LeaveTangent));
				}

				KeyHandles.Add(BlendedKeys.AllKeyHandles[KeyIndex]);
				KeyAttributes.Add(Attributes);
			}

			if (!KeyHandles.IsEmpty())
			{
				Curve->SetKeyAttributes(KeyHandles, KeyAttributes);
			}
		}
	}
}
}
