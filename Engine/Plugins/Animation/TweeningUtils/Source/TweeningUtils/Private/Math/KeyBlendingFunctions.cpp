// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/KeyBlendingFunctions.h"

#include "HAL/IConsoleManager.h"
#include "Math/Vector2D.h"

namespace UE::TweeningUtils
{
double Blend_ControlsToTween(double InBlendValue, const FVector2d& InBeforeBlendRange, const FVector2d& InAfterBlendRange)
{
	// Classic tween will move all to same location, not based on current time at all just blend and values
	const double NormalizedBlendValue = (InBlendValue + 1.0f) * 0.5f;
	const double Value = InBeforeBlendRange.Y + (InAfterBlendRange.Y - InBeforeBlendRange.Y) * (NormalizedBlendValue);
	return Value;
}

double Blend_PushPull(double InBlendValue, const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange)
{
	if (FMath::IsNearlyEqual(InAfterBlendRange.X, InBeforeBlendRange.X))
	{
		return InCurrent.Y;
	}
	const double T = (InCurrent.X - InBeforeBlendRange.X) / (InAfterBlendRange.X - InBeforeBlendRange.X);
	const double ValueAtT = InBeforeBlendRange.Y + T * (InAfterBlendRange.Y - InBeforeBlendRange.Y);
	double NewValue;
	if (InBlendValue < 0.0)
	{
		NewValue = InCurrent.Y + (-1.0 * InBlendValue) * (ValueAtT - InCurrent.Y);
	}
	else
	{
		const double AmplifyValueAtT = InCurrent.Y + (InCurrent.Y - ValueAtT);
		NewValue = InCurrent.Y + InBlendValue * (AmplifyValueAtT - InCurrent.Y);
	}
	return NewValue;
}

double Blend_Neighbor(double InBlendValue, const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange)
{
	double NewValue = InCurrent.Y;
	if (InBlendValue < 0.0)
	{
		NewValue = InCurrent.Y + (-1.0 * InBlendValue) * (InBeforeBlendRange.Y - InCurrent.Y);
	}
	else
	{
		NewValue = InCurrent.Y + InBlendValue * (InAfterBlendRange.Y - InCurrent.Y);
	}
	return NewValue;
}

double Blend_ScaleFromNeighborLeft(double InBlendValue, const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent)
{
	// Scale the current key toward the left neighbor: the factor of 2 makes a blend of -0.5 land exactly on the
	// neighbor and -1.0 overshoot to its mirror (2*Neighbor - Current). 0 is identity.
	return InCurrent.Y + 2.0 * (InCurrent.Y - InBeforeBlendRange.Y) * InBlendValue;
}

double Blend_ScaleFromNeighborRight(double InBlendValue, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange)
{
	// Mirror of Blend_ScaleFromNeighborLeft: a blend of +0.5 lands on the right neighbor and +1.0 overshoots to its mirror.
	return InCurrent.Y + 2.0 * (InAfterBlendRange.Y - InCurrent.Y) * InBlendValue;
}

double Blend_Relative(double InBlendValue,
	const FVector2d& InBeforeBlendRange, const FVector2d& InFirstBlended,
	const FVector2d& InCurrent,
	const FVector2d& InLastBlended, const FVector2d& InAfterBlendRange
)
{
	double NewValue = InCurrent.Y;
	if (InBlendValue < 0.0)
	{
		NewValue = InCurrent.Y + (-1.0 * InBlendValue) * (InBeforeBlendRange.Y - InFirstBlended.Y);
	}
	else
	{
		NewValue = InCurrent.Y + InBlendValue * (InAfterBlendRange.Y - InLastBlended.Y);
	}
	return NewValue;
}

namespace Private::BlendToEase
{ 

static TAutoConsoleVariable<float> CVarEaseSlopeMultiplier(
	  TEXT("Tweening.Ease.SlopeMultiplier"),
	  6.0f,
	  TEXT("Controls the maximum slope of the Ease blend curve (at 100% slider). Higher = sharper peak curve.")
	  );

static TAutoConsoleVariable<float> CVarEaseSlopeExponent(
	TEXT("Tweening.Ease.SlopeExponent"),
	2.0f,
	TEXT("Controls how aggressively the Ease slope grows with slider position. "
		 "1.0 = linear, 2.0 = smoother behavior (gentler at low slider, sharper only at high slider).")
		 );

static TAutoConsoleVariable<int32> CVarEasyEaseCurveMode(
	TEXT("Tweening.EasyEase.CurveMode"),
	1,
	TEXT("Shape used by Blend_EasyEase to interpolate the blended keys between the first and last key of the selection.\n"
		 "The key's value is pulled toward Lerp(First.Y, Last.Y, Shape(Ratio)), where Ratio is the key's normalized X position.\n"
		 "  0 = Linear        (Shape = Ratio; straight line between endpoints)\n"
		 "  1 = Ease-in-out   (smooth S-curve / smoothstep; slow at both ends, fast in the middle) [default]\n"
		 "  2 = Ease-in       (Shape = Pow(Ratio, Slope); slow start, fast near the end)\n"
		 "  3 = Ease-out      (Shape = 1 - Pow(1 - Ratio, Slope); fast start, slow near the end)\n"
		 "A negative slider value mirrors the chosen shape across y=x, producing the inverse 'anti-ease' (fast at the\n"
		 "ends, slow in the middle for mode 1). Slope/steepness is driven by Tweening.EasyEase.SCurveSlope.")
		 );

static TAutoConsoleVariable<float> CVarEasyEaseSCurveSlope(
	TEXT("Tweening.EasyEase.SCurveSlope"),
	2.0f,
	TEXT("Steepness exponent for the Blend_EasyEase S-curve / ease-in / ease-out shapes. "
		 "2.0 = classic smoothstep-like S; higher = sharper transition, 1.0 = (nearly) linear. "
		 "The negative slider side uses the reciprocal (1/Slope) to mirror the shape into the anti-ease.")
		 );


static float SCurve(float X, float Slope, float Width, float Height, float XShift, float YShift)
{
	if (X > (XShift + Width))
	{
		return(Height + YShift);
	}
	if (X < XShift)
	{
		return YShift;
	}

	const float Val = Height * (FMath::Pow((X - XShift), Slope) / (FMath::Pow(X - XShift, Slope) + FMath::Pow((Width - (X - XShift)), Slope))) + YShift;
	return Val;
}
}

double Blend_Ease(
	double InBlendValue, 
	const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange
	)
{
	if (FMath::IsNearlyEqual(InAfterBlendRange.X, InBeforeBlendRange.X))
	{
		return InCurrent.Y;
	}
	const double Source = InCurrent.Y;
	const double FullTimeDiff = InAfterBlendRange.X - InBeforeBlendRange.X;
	const double X = InCurrent.X - InBeforeBlendRange.X;
	const double Ratio = X / FullTimeDiff;
	double Shift, Delta, Base;
	if (InBlendValue > 0)
	{
		Shift = -1.0;
		Delta = InAfterBlendRange.Y - Source;
		Base = Source;
	}
	else
	{
		Shift = 0.0;
		Delta = Source - InBeforeBlendRange.Y;
		Base = InBeforeBlendRange.Y;
	}
	
	const float SlopeMultiplier = Private::BlendToEase::CVarEaseSlopeMultiplier.GetValueOnAnyThread();
	const float SlopeExponent   = Private::BlendToEase::CVarEaseSlopeExponent.GetValueOnAnyThread();
	const double AbsValue = FMath::Abs(InBlendValue);
	const double Slope = SlopeMultiplier * FMath::Pow(AbsValue, SlopeExponent);
	
	const double EaseY = Private::BlendToEase::SCurve(Ratio, Slope, 2.0, 2.0, Shift, Shift);
	const double NewValue = Base + (Delta * EaseY);

	return NewValue;
}

double Blend_EasyEase(
	double InBlendValue,
	const FVector2d& InFirstInBlendRange, const FVector2d& InCurrent, const FVector2d& InLastInBlendRange
	)
{
	if (FMath::IsNearlyEqual(InLastInBlendRange.X, InFirstInBlendRange.X))
	{
		return InCurrent.Y;
	}

	// S-curve (ease-in, ease-out) position blend.
	//
	// The blended keys are reshaped so their values follow a smooth path from the first key to the last key of the
	// selection. For a key at normalized X position Ratio in [0,1], the ideal value is:
	//     TargetY = Lerp(First.Y, Last.Y, Shape(Ratio))
	// where Shape() is the easing curve selected by Tweening.EasyEase.CurveMode (default: a smooth S-curve that is
	// slow at both ends and fast in the middle). The slider magnitude controls how far each key is pulled from its
	// current value toward that ideal, so 0 leaves the keys untouched and 1 fully snaps them onto the curve.
	//
	// The slider's SIGN picks the curve direction:
	//   - Positive: ease-in/ease-out (S-curve) - slow at both ends, fast in the middle.
	//   - Negative: the inverse "anti-ease" - fast at both ends, slow in the middle.
	// Reflecting any of these shapes across the diagonal y=x (which is exactly the inverse curve) is equivalent to
	// raising to the reciprocal exponent, so flipping the slope exponent's reciprocal on the negative side yields the
	// anti-ease for every mode. The blend stays continuous through 0 because the magnitude (pull strength) is 0 there.
	const double FullTimeDiff = InLastInBlendRange.X - InFirstInBlendRange.X;
	const double Ratio = (InCurrent.X - InFirstInBlendRange.X) / FullTimeDiff;

	// Reciprocal exponent on the negative side mirrors the shape across y=x. Clamp first so 1/Slope stays finite.
	const double ConfiguredSlope = FMath::Max<double>(Private::BlendToEase::CVarEasyEaseSCurveSlope.GetValueOnAnyThread(), UE_DOUBLE_KINDA_SMALL_NUMBER);
	const double Slope = (InBlendValue >= 0.0) ? ConfiguredSlope : 1.0 / ConfiguredSlope;
	const double AbsValue = FMath::Abs(InBlendValue);

	// Shape(Ratio): map the normalized position [0,1] -> [0,1] with the selected easing.
	double Shape;
	switch (Private::BlendToEase::CVarEasyEaseCurveMode.GetValueOnAnyThread())
	{
	case 0: // Linear
		Shape = Ratio;
		break;
	case 2: // Ease-in
		Shape = FMath::Pow(Ratio, Slope);
		break;
	case 3: // Ease-out
		Shape = 1.0 - FMath::Pow(1.0 - Ratio, Slope);
		break;
	case 1: // Ease-in-out (smooth S-curve) [default]
	default:
		// Reuse the shared sigmoid helper: x^s / (x^s + (w-x)^s) over a unit-width, unit-height domain.
		Shape = Private::BlendToEase::SCurve(Ratio, Slope, 1.0, 1.0, 0.0, 0.0);
		break;
	}

	const double TargetY = InFirstInBlendRange.Y + Shape * (InLastInBlendRange.Y - InFirstInBlendRange.Y);
	return InCurrent.Y + AbsValue * (TargetY - InCurrent.Y);
}

double Blend_BlendToTrajectory(double InBlendValue,
	const FVector2d& InCurrent,
	const TOptional<FVector2d>& InPrevPrev, const TOptional<FVector2d>& InPrev,
	const TOptional<FVector2d>& InNext, const TOptional<FVector2d>& InNextNext
	)
{
	if (FMath::IsNearlyZero(InBlendValue))
	{
		return InCurrent.Y;
	}

	// A "line" is two reference keys (KeyA before KeyB) and the slope between them. Slope is undefined when X's coincide.
	struct FLine
	{
		FVector2d KeyA;
		FVector2d KeyB;
		double Slope;
		double SumX() const { return KeyA.X + KeyB.X; } // 2*midpoint.X; used for mirroring InCurrent.X around the midpoint.
		double EvaluateAt(double X) const { return KeyA.Y + Slope * (X - KeyA.X); }
	};
	TOptional<FLine> LeftLine;
	TOptional<FLine> RightLine;

	if (InPrevPrev.IsSet() && InPrev.IsSet() && !FMath::IsNearlyEqual(InPrev->X, InPrevPrev->X))
	{
		const double Slope = (InPrev->Y - InPrevPrev->Y) / (InPrev->X - InPrevPrev->X);
		LeftLine = FLine{ *InPrevPrev, *InPrev, Slope };
	}
	if (InNext.IsSet() && InNextNext.IsSet() && !FMath::IsNearlyEqual(InNextNext->X, InNext->X))
	{
		const double Slope = (InNextNext->Y - InNext->Y) / (InNextNext->X - InNext->X);
		RightLine = FLine{ *InNext, *InNextNext, Slope };
	}

	// Pick line and evaluation time per the spec:
	//  - Both sides present (typical selected-keys case):  +1 -> LeftLine(InCurrent.X), -1 -> RightLine(InCurrent.X).
	//  - Only one side present (no-selection workflow inserting a key past the boundary):
	//      use that side's line; the same-sign anchor evaluates at InCurrent.X; the opposite-sign anchor mirrors
	//      InCurrent.X across the line's midpoint (so a key at frame 15 against (5,50)-(10,100) gives -1 -> line(0) = 0).
	const bool bUseLeftAtCurrent = InBlendValue >= 0.0;
	TOptional<FLine> ActiveLine;
	double ActiveX = InCurrent.X;
	if (LeftLine.IsSet() && RightLine.IsSet())
	{
		ActiveLine = bUseLeftAtCurrent ? LeftLine : RightLine;
	}
	else if (LeftLine.IsSet())
	{
		ActiveLine = LeftLine;
		if (!bUseLeftAtCurrent)
		{
			ActiveX = LeftLine->SumX() - InCurrent.X;
		}
	}
	else if (RightLine.IsSet())
	{
		ActiveLine = RightLine;
		if (!bUseLeftAtCurrent)
		{
			ActiveX = RightLine->SumX() - InCurrent.X;
		}
	}
	else
	{
		return InCurrent.Y;
	}

	const double TargetY = ActiveLine->EvaluateAt(ActiveX);
	return InCurrent.Y + FMath::Abs(InBlendValue) * (TargetY - InCurrent.Y);
}

double Blend_SmoothRough(double InBlendValue, const FVector2d& InBeforeCurrent, const FVector2d& InCurrent, const FVector2d& InAfterCurrent)
{
	const double PrevVal = InBeforeCurrent.Y;
	const double CurVal = InCurrent.Y;
	const double NextVal = InAfterCurrent.Y;
	const double NewValue = (PrevVal * 0.25 + CurVal * 0.5 + NextVal * 0.25);
	if (InBlendValue < 0.0)
	{
		return InCurrent.Y + (-1.0 * InBlendValue) * (NewValue - InCurrent.Y);
	}
	else
	{
		return InCurrent.Y + InBlendValue * (InCurrent.Y - NewValue);
	}
}

double Blend_OffsetTime(
	double InBlendValue, const FVector2d& InCurrent,
	const FVector2d& InFirstBlended, const FVector2d& InLastBlended,
	const TFunctionRef<double(double X)>& InEvaluate
	)
{
	if (FMath::IsNearlyZero(InBlendValue))
	{
		return InCurrent.Y;
	}

	// A periodic function's period is the delta X at which y values start repeating. E.g. for sin(x), it's 2*PI.
	const double Period = InLastBlended.X - InFirstBlended.X;
	const double ShiftAmount = Period * InBlendValue;
	const double ShiftedX = InCurrent.X - ShiftAmount; // For function g to shift f to the right by a, g(x) := f(x - a).

	// InEvaluate samples the whole curve, not just the blended range, so keys shifted past the selection take on the real
	// values of the surrounding animation; past the curve's own bounds its extrapolation (cyclic, constant, ...) answers.
	// Earlier implementations faded to the neighbouring key instead, which collapsed the entire selection onto a single
	// value as soon as the shift exceeded the selection's length.
	return InEvaluate(ShiftedX);
}

double Blend_ToNoise(double InBlendValue, const FVector2d& InCurrent,
	double InFrameNumber, double InFrequency, double InAmplitude, double InSeedOffset
	)
{
	if (FMath::IsNearlyZero(InBlendValue))
	{
		return InCurrent.Y;
	}

	// Sample Perlin noise over the key's frame number so neighbouring keys pick up different offsets. InSeedOffset
	// shifts the sample point: it varies the pattern between drags and keeps us off the integer lattice, where
	// FMath::PerlinNoise1D returns exactly 0.
	const double NoiseInput = InFrameNumber * InFrequency + InSeedOffset;
	const double Noise = FMath::PerlinNoise1D(static_cast<float>(NoiseInput));
	return InCurrent.Y + InBlendValue * InAmplitude * Noise;
}

double Blend_ToWave(double InBlendValue, const FVector2d& InCurrent,
	double InFrameNumber, double InPeriodFrames, double InFrequencyOffset, double InAmplitude
	)
{
	if (FMath::IsNearlyZero(InBlendValue) || InPeriodFrames <= 0.0)
	{
		return InCurrent.Y;
	}

	// One full sine cycle spans InPeriodFrames frames; InFrequencyOffset shifts the phase.
	const double Radians = 2.0 * UE_DOUBLE_PI * (InFrameNumber / InPeriodFrames) + InFrequencyOffset;
	const double Wave = FMath::Sin(Radians);
	return InCurrent.Y + InBlendValue * InAmplitude * Wave;
}
}
