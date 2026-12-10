// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingData.h"

#include "Math/UnrealMathUtility.h"
#include "TimePosing/TimePosingSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TimePosingData)

namespace UE::AIE::TimePosing::Private
{
	/** Map a 0..1 alpha through the chosen falloff curve. */
	static double ApplyFalloff(double Alpha, ETimePosingFalloff Falloff)
	{
		Alpha = FMath::Clamp(Alpha, 0.0, 1.0);
		switch (Falloff)
		{
		case ETimePosingFalloff::EaseIn:
			return Alpha * Alpha;
		case ETimePosingFalloff::EaseOut:
			return 1.0 - (1.0 - Alpha) * (1.0 - Alpha);
		case ETimePosingFalloff::EaseInEaseOut:
		{
			// Rational S-curve matching the tween tool's default Ease-in-out (TweeningUtils
			// Blend_EasyEase, SCurve exponent 2): slow at both ends, fast in the middle, symmetric
			// about 0.5. Alpha is clamped to [0,1] above, so A + B is always >= 0.5.
			const double A = Alpha * Alpha;
			const double B = (1.0 - Alpha) * (1.0 - Alpha);
			return A / (A + B);
		}
		case ETimePosingFalloff::Linear:
		default:
			return Alpha;
		}
	}

	/** @return the falloff curve to use, read live from the project settings (never frozen). */
	static ETimePosingFalloff GetSettingsFalloff()
	{
		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		return Settings ? Settings->Falloff : ETimePosingFalloff::EaseInEaseOut;
	}

	/** Snap a tick value to the nearest multiple of InTicksPerDisplayFrame. Negative values round correctly. */
	static int32 SnapTicks(int32 InTicks, int32 InTicksPerDisplayFrame)
	{
		if (InTicksPerDisplayFrame <= 1)
		{
			return InTicks;
		}
		return FMath::DivideAndRoundNearest(InTicks, InTicksPerDisplayFrame) * InTicksPerDisplayFrame;
	}
}

UTimePosingData::UTimePosingData()
{
	SetFlags(RF_Transactional);
}

void UTimePosingData::SetTicksPerDisplayFrame(int32 InTicksPerDisplayFrame)
{
	TicksPerDisplayFrame = FMath::Max(InTicksPerDisplayFrame, 1);
}

FFrameNumber UTimePosingData::SnapToDisplayFrame(FFrameNumber InTime) const
{
	return FFrameNumber(UE::AIE::TimePosing::Private::SnapTicks(InTime.Value, TicksPerDisplayFrame));
}

void UTimePosingData::SeedAroundCenter(FFrameNumber InCenter, FFrameNumber InCenterHalfWidth, FFrameNumber InFalloffWidth)
{
	using namespace UE::AIE::TimePosing::Private;

	// Snap the center so all four derived anchors land cleanly on display frames once the widths
	// are also snapped. The center half-width is allowed to be zero (collapsed middle) but never
	// negative. The falloff width is floor-clamped to one display frame so the falloff zones
	// always have non-zero pixel extent - that's what keeps the far anchor bars visually distinct
	// from the middle bars in the collapsed-middle case.
	const int32 SnappedCenter = SnapTicks(InCenter.Value, TicksPerDisplayFrame);
	const int32 SnappedHalf = FMath::Max(SnapTicks(InCenterHalfWidth.Value, TicksPerDisplayFrame), 0);
	const int32 SnappedFalloff = FMath::Max(SnapTicks(InFalloffWidth.Value, TicksPerDisplayFrame), TicksPerDisplayFrame);

	MiddleLeft  = FFrameNumber(SnappedCenter - SnappedHalf);
	MiddleRight = FFrameNumber(SnappedCenter + SnappedHalf);
	FarLeft     = FFrameNumber(MiddleLeft.Value  - SnappedFalloff);
	FarRight    = FFrameNumber(MiddleRight.Value + SnappedFalloff);
}

UE::AIE::TimePosing::EAnchor UTimePosingData::MoveAnchor(UE::AIE::TimePosing::EAnchor InAnchor, FFrameNumber InRequestedTime)
{
	using namespace UE::AIE::TimePosing;
	using namespace UE::AIE::TimePosing::Private;

	const int32 Gap = FMath::Max(TicksPerDisplayFrame, 1);
	const int32 Requested = SnapTicks(InRequestedTime.Value, TicksPerDisplayFrame);

	switch (InAnchor)
	{
	case EAnchor::FarLeft:
		FarLeft = FFrameNumber(FMath::Min(Requested, MiddleLeft.Value - Gap));
		return EAnchor::FarLeft;

	case EAnchor::FarRight:
		FarRight = FFrameNumber(FMath::Max(Requested, MiddleRight.Value + Gap));
		return EAnchor::FarRight;

	case EAnchor::MiddleLeft:
		if (Requested > MiddleRight.Value)
		{
			// Crossing - swap names so the anchor at the user's new position becomes MiddleRight
			// and MiddleLeft inherits the spot the old MiddleRight was vacating.
			const int32 OldMiddleRight = MiddleRight.Value;
			const int32 NewMiddleRight = FMath::Min(Requested, FarRight.Value - Gap);

			if (OldMiddleRight - MiddleLeft.Value <= Gap)
			{
				// Close-neighbor exception: the two middles were stacked (collapsed onto the same
				// frame, or one display frame apart - either way the user couldn't visually pick
				// one over the other). Treat the drag as if they had grabbed the OTHER middle.
				// MiddleLeft stays anchored, MiddleRight jumps to the snapped request.
				MiddleRight = FFrameNumber(NewMiddleRight);
				return EAnchor::MiddleRight;
			}

			MiddleRight = FFrameNumber(NewMiddleRight);
			MiddleLeft = FFrameNumber(OldMiddleRight);
			return EAnchor::MiddleRight;
		}

		// Clamp against neighbors. MiddleLeft is allowed to touch MiddleRight (collapsed middle
		// band is a supported state), but must stay strictly inside FarLeft + one display frame.
		MiddleLeft = FFrameNumber(FMath::Clamp(Requested,
			FarLeft.Value + Gap,
			MiddleRight.Value));
		return EAnchor::MiddleLeft;

	case EAnchor::MiddleRight:
		if (Requested < MiddleLeft.Value)
		{
			// Mirror of the MiddleLeft crossing logic above.
			const int32 OldMiddleLeft = MiddleLeft.Value;
			const int32 NewMiddleLeft = FMath::Max(Requested, FarLeft.Value + Gap);

			if (MiddleRight.Value - OldMiddleLeft <= Gap)
			{
				MiddleLeft = FFrameNumber(NewMiddleLeft);
				return EAnchor::MiddleLeft;
			}

			MiddleLeft = FFrameNumber(NewMiddleLeft);
			MiddleRight = FFrameNumber(OldMiddleLeft);
			return EAnchor::MiddleLeft;
		}

		// Mirror of the MiddleLeft clamp - touching MiddleLeft is OK, FarRight must stay one
		// display frame away.
		MiddleRight = FFrameNumber(FMath::Clamp(Requested,
			MiddleLeft.Value,
			FarRight.Value - Gap));
		return EAnchor::MiddleRight;
	}

	return InAnchor;
}

bool UTimePosingData::SetAnchors(FFrameNumber InFarLeft, FFrameNumber InMiddleLeft, FFrameNumber InMiddleRight, FFrameNumber InFarRight)
{
	using namespace UE::AIE::TimePosing::Private;

	if (InFarLeft >= InMiddleLeft || InMiddleLeft > InMiddleRight || InMiddleRight >= InFarRight)
	{
		return false;
	}

	// Snaps to the display frame grid and keeps each far anchor at least one grid step outside its middle anchor.
	const int64 Gap = FMath::Max(TicksPerDisplayFrame, 1);
	const int32 NewMiddleLeft = SnapTicks(InMiddleLeft.Value, TicksPerDisplayFrame);
	const int32 NewMiddleRight = SnapTicks(InMiddleRight.Value, TicksPerDisplayFrame);
	const int64 NewFarLeft = FMath::Min<int64>(SnapTicks(InFarLeft.Value, TicksPerDisplayFrame), NewMiddleLeft - Gap);
	const int64 NewFarRight = FMath::Max<int64>(SnapTicks(InFarRight.Value, TicksPerDisplayFrame), NewMiddleRight + Gap);
	if (NewFarLeft < MIN_int32 || NewFarRight > MAX_int32)
	{
		return false;
	}

	FarLeft = FFrameNumber(static_cast<int32>(NewFarLeft));
	MiddleLeft = FFrameNumber(NewMiddleLeft);
	MiddleRight = FFrameNumber(NewMiddleRight);
	FarRight = FFrameNumber(static_cast<int32>(NewFarRight));
	return true;
}

FFrameNumber UTimePosingData::GetAnchorTime(UE::AIE::TimePosing::EAnchor InAnchor) const
{
	using namespace UE::AIE::TimePosing;
	switch (InAnchor)
	{
	case EAnchor::FarLeft:     return FarLeft;
	case EAnchor::MiddleLeft:  return MiddleLeft;
	case EAnchor::MiddleRight: return MiddleRight;
	case EAnchor::FarRight:    return FarRight;
	}
	return FFrameNumber(0);
}

TOptional<double> UTimePosingData::ComputeWeight(FFrameNumber InKeyFrame) const
{
	using namespace UE::AIE::TimePosing::Private;

	const int32 Key = InKeyFrame.Value;
	TOptional<double> Value;
	if (Key <= FarLeft.Value || Key >= FarRight.Value)
	{
		return Value;
	}
	if (Key >= MiddleLeft.Value && Key <= MiddleRight.Value)
	{
		Value = 1.0;
		return Value;
	}

	// Both falloff sides use the curve configured in the project settings, read live here so a
	// change to the setting affects already-seeded ranges on the next weight computation.
	const ETimePosingFalloff Falloff = GetSettingsFalloff();

	if (Key < MiddleLeft.Value)
	{
		// Left falloff: alpha = 0 at FarLeft, 1 at MiddleLeft
		const double Denom = static_cast<double>(MiddleLeft.Value - FarLeft.Value);
		if (Denom <= 0.0)
		{
			return Value;
		}
		const double Alpha = static_cast<double>(Key - FarLeft.Value) / Denom;
		Value = ApplyFalloff(Alpha, Falloff);
		return Value;
	}

	// Right falloff: alpha = 1 at MiddleRight, 0 at FarRight
	const double Denom = static_cast<double>(FarRight.Value - MiddleRight.Value);
	if (Denom <= 0.0)
	{
		return Value;
	}
	const double Alpha = 1.0 - (static_cast<double>(Key - MiddleRight.Value) / Denom);
	Value = ApplyFalloff(Alpha, Falloff);
	return Value;
}

TOptional<double> UTimePosingData::ComputeFullDelta(FFrameNumber InTime, double InDelta) const
{
	const TOptional<double> Weight = ComputeWeight(InTime);
	if (!Weight.IsSet() || *Weight <= 0.0)
	{
		return TOptional<double>();
	}
	return InDelta / *Weight;
}

double UTimePosingData::EvaluateFalloff(double InAlpha)
{
	using namespace UE::AIE::TimePosing::Private;
	return ApplyFalloff(InAlpha, GetSettingsFalloff());
}

void UTimePosingData::ApplyRangeLink(FFrameNumber InRangeStart, FFrameNumber InRangeEnd, FFrameNumber InPivot)
{
	using namespace UE::AIE::TimePosing::Private;

	const int32 Gap = FMath::Max(TicksPerDisplayFrame, 1);

	// FarLeft one frame before the range start, FarRight at the exclusive end; at least two frames apart.
	RangePivot = FFrameNumber(SnapTicks(InPivot.Value, TicksPerDisplayFrame));
	FarLeft    = FFrameNumber(SnapTicks(InRangeStart.Value, TicksPerDisplayFrame) - Gap);
	FarRight   = FFrameNumber(FMath::Max(SnapTicks(InRangeEnd.Value, TicksPerDisplayFrame), FarLeft.Value + 2 * Gap));

	LayoutRangeMiddles();
}

void UTimePosingData::ResetRangeHalfWidths()
{
	using namespace UE::AIE::TimePosing::Private;

	const int32 Gap = FMath::Max(TicksPerDisplayFrame, 1);
	const int32 CenterFrames = FMath::DivideAndRoundNearest(FMath::Max(MiddleRight.Value - MiddleLeft.Value, 0), Gap);

	RangeLeftHalfWidth  = FFrameNumber((CenterFrames / 2) * Gap);
	RangeRightHalfWidth = FFrameNumber((CenterFrames - CenterFrames / 2) * Gap);
}

UE::AIE::TimePosing::EAnchor UTimePosingData::MoveRangeLinkedMiddle(UE::AIE::TimePosing::EAnchor InAnchor, FFrameNumber InRequestedTime, bool bInAllowStackedRedirect)
{
	using namespace UE::AIE::TimePosing;
	using namespace UE::AIE::TimePosing::Private;

	const int32 Gap = FMath::Max(TicksPerDisplayFrame, 1);
	const int32 Requested = SnapTicks(InRequestedTime.Value, TicksPerDisplayFrame);

	// Stacked middles: a drag across the pivot moves the other middle.
	if (bInAllowStackedRedirect && MiddleLeft == MiddleRight)
	{
		if (InAnchor == EAnchor::MiddleLeft && Requested > RangePivot.Value)
		{
			InAnchor = EAnchor::MiddleRight;
		}
		else if (InAnchor == EAnchor::MiddleRight && Requested < RangePivot.Value)
		{
			InAnchor = EAnchor::MiddleLeft;
		}
	}

	if (InAnchor == EAnchor::MiddleLeft)
	{
		// MiddleLeft lives in [FarLeft + Gap, min(Pivot, FarRight - Gap)]; empty when the pivot is left of the range.
		const int32 Lo = FarLeft.Value + Gap;
		const int32 Hi = FMath::Min(RangePivot.Value, FarRight.Value - Gap);
		if (Lo <= Hi)
		{
			RangeLeftHalfWidth = FFrameNumber(RangePivot.Value - FMath::Clamp(Requested, Lo, Hi));
		}
	}
	else if (InAnchor == EAnchor::MiddleRight)
	{
		// MiddleRight lives in [max(Pivot, FarLeft + Gap), FarRight - Gap]; empty when the pivot is right of the range.
		const int32 Lo = FMath::Max(RangePivot.Value, FarLeft.Value + Gap);
		const int32 Hi = FarRight.Value - Gap;
		if (Lo <= Hi)
		{
			RangeRightHalfWidth = FFrameNumber(FMath::Clamp(Requested, Lo, Hi) - RangePivot.Value);
		}
	}

	LayoutRangeMiddles();
	return InAnchor;
}

void UTimePosingData::LayoutRangeMiddles()
{
	using namespace UE::AIE::TimePosing::Private;

	const int32 Gap = FMath::Max(TicksPerDisplayFrame, 1);
	const int32 Lo = FarLeft.Value + Gap;
	const int32 Hi = FMath::Max(FarRight.Value - Gap, Lo);

	MiddleLeft  = FFrameNumber(FMath::Clamp(SnapTicks(RangePivot.Value - RangeLeftHalfWidth.Value, TicksPerDisplayFrame), Lo, Hi));
	MiddleRight = FFrameNumber(FMath::Clamp(SnapTicks(RangePivot.Value + RangeRightHalfWidth.Value, TicksPerDisplayFrame), MiddleLeft.Value, Hi));
}
