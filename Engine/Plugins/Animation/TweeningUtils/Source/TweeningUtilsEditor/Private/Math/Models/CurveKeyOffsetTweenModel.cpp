// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Models/CurveKeyOffsetTweenModel.h"

#include "CurveEditor.h"
#include "TweenSettings.h"
#include "Math/CurveBlending.h"
#include "Math/KeyBlendingFunctions.h"
#include "Math/UnrealMathUtility.h"

namespace UE::TweeningUtilsEditor
{
FCurveKeyOffsetTweenModel::FCurveKeyOffsetTweenModel(TAttribute<TWeakPtr<FCurveEditor>> InWeakCurveEditor)
	: WeakCurveEditor(MoveTemp(InWeakCurveEditor))
{}

void FCurveKeyOffsetTweenModel::StartBlendOperation()
{
	const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Get().Pin();
	ContiguousKeySelection = CurveEditor ? FContiguousKeyMapping(*CurveEditor) : FContiguousKeyMapping{};

	// Cache the display rate so key times (seconds) can be expressed as frame numbers during the drag.
	// Fall back to the default DisplayRate if the curve editor has no snap rate bound.
	if (CurveEditor && CurveEditor->InputSnapRateAttribute.IsSet())
	{
		const FFrameRate SnapRate = CurveEditor->InputSnapRateAttribute.Get();
		if (SnapRate.IsValid())
		{
			DisplayRate = SnapRate;
		}
	}

	OnStartBlend();
}

void FCurveKeyOffsetTweenModel::StopBlendOperation()
{
	ContiguousKeySelection.KeyMap.Empty(ContiguousKeySelection.KeyMap.Num());
}

double FCurveKeyOffsetTweenModel::TimeToFrame(double InTimeSeconds) const
{
	// InputSnapRate is the display frame rate (e.g. 30 fps), so seconds * fps == frame number.
	return InTimeSeconds * DisplayRate.AsDecimal();
}

void FCurveKeyOffsetTweenModel::BlendValues(float InNormalizedValue)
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
		return ComputeBlendedValue(CurveId, ScaledBlendValue, CurrentKey, TimeToFrame(CurrentKey.X));
	});
}

bool FCurveKeyOffsetTweenModel::HasBlendTarget() const
{
	return ContiguousKeySelection.HasAnyBlendRange();
}

void FCurveNoiseTweenModel::OnStartBlend()
{
	// Roll a fresh random offset into the noise field for each blended curve, so the pattern differs every drag and
	// each curve gets its own independent noise (identical curves don't pick up the exact same jitter).
	SeedOffsetByCurve.Reset();
	for (const TPair<FCurveModelID, FContiguousKeyMapping::FContiguousKeysArray>& Pair : ContiguousKeySelection.KeyMap)
	{
		SeedOffsetByCurve.Add(Pair.Key, FMath::FRandRange(0.0f, 10000.0f));
	}
}

double FCurveNoiseTweenModel::ComputeBlendedValue(const FCurveModelID& InCurveId, double InScaledBlendValue, const FVector2d& InCurrentKey, double InFrameNumber) const
{
	const UTweenSettings* Settings = GetDefault<UTweenSettings>();
	const double SeedOffset = SeedOffsetByCurve.FindRef(InCurveId);
	return TweeningUtils::Blend_ToNoise(
		InScaledBlendValue, InCurrentKey, InFrameNumber,
		Settings->NoiseFrequency, Settings->NoiseAmplitude, SeedOffset
		);
}

double FCurveWaveTweenModel::ComputeBlendedValue(const FCurveModelID& /*InCurveId*/, double InScaledBlendValue, const FVector2d& InCurrentKey, double InFrameNumber) const
{
	// The wave blends identically for every curve, so the curve id is intentionally unused here.
	const UTweenSettings* Settings = GetDefault<UTweenSettings>();
	// Express the period (in seconds) in frames so the wave matches the requested frequency at the current frame rate.
	const double PeriodFrames = TimeToFrame(Settings->WavePeriodSeconds);
	return TweeningUtils::Blend_ToWave(
		InScaledBlendValue, InCurrentKey, InFrameNumber,
		PeriodFrames, Settings->WaveFrequencyOffset, Settings->WaveAmplitude
		);
}
}
