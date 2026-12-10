// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneMarkedFrame.h"
#include "Misc/FrameRate.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "UObject/UE5MainStreamObjectVersion.h"

namespace UE::MovieScene::Private
{

static void OrderStartAndEnd(FFrameNumber& InOutStartFrame, FFrameNumber& InOutEndFrame)
{
	if (InOutEndFrame < InOutStartFrame)
	{
		Swap(InOutStartFrame, InOutEndFrame);
	}
}

/** @return The closed bound's frame, falling back to the other bound, then to frame 0 */
static FFrameNumber ResolveBoundFrame(const TRangeBound<FFrameNumber>& InPrimary, const TRangeBound<FFrameNumber>& InFallback)
{
	if (InPrimary.IsClosed())
	{
		return InPrimary.GetValue();
	}
	return InFallback.IsClosed() ? InFallback.GetValue() : FFrameNumber(0);
}

} // namespace UE::MovieScene::Private

PRAGMA_DISABLE_DEPRECATION_WARNINGS
FMovieSceneMarkedFrame::FMovieSceneMarkedFrame()
	: Range(FMovieSceneFrameRange())
	, FrameNumber(0)
	, Label(FString())
#if WITH_EDITORONLY_DATA
	, Comment(FString())
	, CustomColor(0.f, 1.f, 1.f, 0.4f)
#endif
	, bIsDeterminismFence(false)
	, bIsInclusiveTime(false)
{
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

FMovieSceneMarkedFrame::FMovieSceneMarkedFrame(const FFrameNumber InFrameNumber)
	: FMovieSceneMarkedFrame(InFrameNumber, InFrameNumber)
{
}

FMovieSceneMarkedFrame::FMovieSceneMarkedFrame(const FFrameNumber InStartFrame, const FFrameNumber InEndFrame)
	: FMovieSceneMarkedFrame()
{
	// SetRange normalizes inverted input, keeping the documented Start <= End invariant for
	// every entry point (an inverted TRange is empty and breaks OverlapsRange/drawing forever)
	SetRange(InStartFrame, InEndFrame);
}

FFrameNumber FMovieSceneMarkedFrame::GetStartFrame() const
{
	// Reflection paths (details panels on other objects, Python) can author open bounds, which carry
	// no frame value and would fail the bound accessor's check. Fall back like RepairRange, anchoring
	// on the opposite bound.
	return UE::MovieScene::Private::ResolveBoundFrame(Range.Value.GetLowerBound(), Range.Value.GetUpperBound());
}

FFrameNumber FMovieSceneMarkedFrame::GetEndFrame() const
{
	return UE::MovieScene::Private::ResolveBoundFrame(Range.Value.GetUpperBound(), Range.Value.GetLowerBound());
}

bool FMovieSceneMarkedFrame::IsRange() const
{
	return GetStartFrame() != GetEndFrame();
}

bool FMovieSceneMarkedFrame::HasSerializedRange() const
{
	return Range.Value.GetLowerBound().IsInclusive() && !Range.Value.GetUpperBound().IsOpen();
}

void FMovieSceneMarkedFrame::MigrateLegacyFrameNumber()
{
	if (!HasSerializedRange())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		SetRangeStartAndEnd(FrameNumber);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
}

TRange<FFrameNumber> FMovieSceneMarkedFrame::GetRange() const
{
	return TRange<FFrameNumber>(GetStartFrame(), GetEndFrame());
}

void FMovieSceneMarkedFrame::SetRange(const FFrameNumber InStartFrame, const FFrameNumber InEndFrame)
{
	FFrameNumber StartFrame = InStartFrame;
	FFrameNumber EndFrame = InEndFrame;
	UE::MovieScene::Private::OrderStartAndEnd(StartFrame, EndFrame);
	SetStartFrame(StartFrame);

	// Store a single-frame mark as inclusive [S, S] rather than exclusive [S, S). The exclusive shape is
	// an empty TRange, and all empty TRanges compare equal, so per-member delta serialization against an
	// archetype (e.g. a Blueprint variable of this struct) could skip the Range (or its FrameNumber
	// mirror) while writing the other, leaving the two diverged on load with no way to tell which
	// carries the saved position.
	if (StartFrame == EndFrame)
	{
		Range.Value.SetUpperBound(TRangeBound<FFrameNumber>::Inclusive(EndFrame));
	}
	else
	{
		SetEndFrame(EndFrame);
	}

	// The deprecated FrameNumber still serializes out, so keep it mirroring the start frame.
	// Older branches that load an asset edited here read the mark's current position, not a stale one.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FrameNumber = StartFrame;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

void FMovieSceneMarkedFrame::SetRangeStartAndEnd(const FFrameNumber InFrameNumber)
{
	SetRange(InFrameNumber, InFrameNumber);
}

void FMovieSceneMarkedFrame::RepairRange()
{
	// The default-constructed range is the never-serialized legacy shape, whose position lives only in
	// the deprecated FrameNumber. Match its exact bound shape rather than TRange equality, which treats
	// every empty range (including the inverted ones this function must repair) as equal to the default.
	const TRangeBound<FFrameNumber>& CurrentLowerBound = Range.Value.GetLowerBound();
	const TRangeBound<FFrameNumber>& CurrentUpperBound = Range.Value.GetUpperBound();
	if (CurrentLowerBound.IsExclusive() && CurrentUpperBound.IsExclusive()
		&& CurrentLowerBound.GetValue() == FFrameNumber(0) && CurrentUpperBound.GetValue() == FFrameNumber(0))
	{
		MigrateLegacyFrameNumber();
		return;
	}

	const FFrameNumber StartFrame = UE::MovieScene::Private::ResolveBoundFrame(CurrentLowerBound, CurrentUpperBound);
	const FFrameNumber EndFrame = UE::MovieScene::Private::ResolveBoundFrame(CurrentUpperBound, CurrentLowerBound);

	SetRange(StartFrame, EndFrame);
}

void FMovieSceneMarkedFrame::SetRangeNoCollapse(FFrameNumber InStartFrame, FFrameNumber InEndFrame)
{
	// A reversing remap legally inverts the two frames, which SetRange would swap. Order here first so
	// the collapse guard below cannot mistake an inverted result for rounding collapse.
	UE::MovieScene::Private::OrderStartAndEnd(InStartFrame, InEndFrame);

	// Independent remapping can land both frames on the same value, which would silently turn a mark
	// range into a single-frame mark and change what it is. Keep remapped ranges at least one frame wide.
	if (IsRange() && InEndFrame <= InStartFrame)
	{
		InEndFrame = InStartFrame + 1;
	}
	SetRange(InStartFrame, InEndFrame);
}

void FMovieSceneMarkedFrame::TransformFrames(const FFrameRate& InFromRate, const FFrameRate& InToRate)
{
	const FFrameNumber NewStartFrame = FFrameRate::TransformTime(GetStartFrame(), InFromRate, InToRate).RoundToFrame();
	const FFrameNumber NewEndFrame = FFrameRate::TransformTime(GetEndFrame(), InFromRate, InToRate).RoundToFrame();
	SetRangeNoCollapse(NewStartFrame, NewEndFrame);
}

bool FMovieSceneMarkedFrame::OverlapsRange(const TRange<FFrameNumber>& InRange) const
{
	const FFrameNumber StartFrame = GetStartFrame();
	const FFrameNumber EndFrame = GetEndFrame();
	return StartFrame == EndFrame
		? InRange.Contains(StartFrame)
		: TRange<FFrameNumber>(StartFrame, EndFrame).Overlaps(InRange);
}

bool FMovieSceneMarkedFrame::ContainsFrame(const FFrameNumber InFrameNumber, const bool bInInclusiveEnd) const
{
	const FFrameNumber StartFrame = GetStartFrame();
	const FFrameNumber EndFrame = GetEndFrame();
	return StartFrame != EndFrame
		&& (bInInclusiveEnd ? InFrameNumber <= EndFrame : InFrameNumber < EndFrame)
		&& StartFrame <= InFrameNumber;
}

bool FMovieSceneMarkedFrame::Identical(const FMovieSceneMarkedFrame* InOther, const uint32 InPortFlags) const
{
#if WITH_EDITORONLY_DATA
	const FName IdName = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, Id);
#endif
	for (TFieldIterator<FProperty> It(StaticStruct()); It; ++It)
	{
#if WITH_EDITORONLY_DATA
		if (It->GetFName() == IdName)
		{
			continue;
		}
#endif
		if (!It->Identical_InContainer(this, InOther, 0, InPortFlags))
		{
			return false;
		}
	}
	return true;
}

bool FMovieSceneMarkedFrame::IsIdenticalTo(const FMovieSceneMarkedFrame& InOther) const
{
	// Two marks with different ids are different marks, whatever their content. The content check below
	// skips the id, so a mark with no id is compared by content alone.
#if WITH_EDITORONLY_DATA
	if (Id.IsValid() && InOther.Id.IsValid() && Id != InOther.Id)
	{
		return false;
	}
#endif
	return GetStartFrame() == InOther.GetStartFrame()
		&& GetEndFrame() == InOther.GetEndFrame()
		&& StaticStruct()->CompareScriptStruct(this, &InOther, 0);
}

#if WITH_EDITORONLY_DATA
const FGuid& FMovieSceneMarkedFrame::GetId() const
{
	return Id;
}
#endif

bool FMovieSceneMarkedFrame::Serialize(FArchive& Ar)
{
	// Registering here puts the version in the summary of every package holding a mark, not just those
	// with a UMovieScene, so PostSerialize's gate never reads -1 and takes the legacy path on a mark
	// that was saved with an authoritative range
	Ar.UsingCustomVersion(FUE5MainStreamObjectVersion::GUID);

	// False defers to the default property serialization, leaving the saved layout unchanged
	return false;
}

void FMovieSceneMarkedFrame::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	// Before MarkedFrameRangeAdded, a diverged mirror is a legacy FrameNumber delta over an
	// archetype-inherited range and the saved position lives in FrameNumber. Since then the range is
	// authoritative, as reflection writes it directly and leaves the mirror stale. Both are captured
	// before RepairRange, whose SetRange re-mirrors FrameNumber and can flip the sentinel.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const FFrameNumber LoadedFrameNumber = FrameNumber;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	const bool bLoadedSerializedRange = HasSerializedRange();

	// RepairRange migrates a legacy mark (position only in the deprecated FrameNumber) and repairs any
	// shape written without SetRange's normalization (hand-edited or externally generated assets).
	// This struct also persists outside movie scenes (Blueprint variables, data assets), where no
	// owner migrates it, so it must run here on load. Ordering the bounds first also keeps the legacy
	// translation below from computing a negative duration off an inverted range.
	RepairRange();

	if (bLoadedSerializedRange
		&& Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) < FUE5MainStreamObjectVersion::MarkedFrameRangeAdded)
	{
		const FFrameNumber StartFrame = GetStartFrame();
		if (LoadedFrameNumber != StartFrame)
		{
			const FFrameNumber RangeDuration = GetEndFrame() - StartFrame;
			SetRange(LoadedFrameNumber, LoadedFrameNumber + RangeDuration);
		}
	}
}

void FMovieSceneMarkedFrame::SetStartFrame(const FFrameNumber InFrameNumber)
{
	Range.Value.SetLowerBound(TRangeBound<FFrameNumber>::Inclusive(InFrameNumber));
}

void FMovieSceneMarkedFrame::SetEndFrame(const FFrameNumber InFrameNumber)
{
	Range.Value.SetUpperBound(TRangeBound<FFrameNumber>::Exclusive(InFrameNumber));
}
