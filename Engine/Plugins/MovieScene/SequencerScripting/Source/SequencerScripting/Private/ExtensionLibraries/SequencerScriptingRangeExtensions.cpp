// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/SequencerScriptingRangeExtensions.h"
#include "SequencerScriptingRange.h"
#include "SequencerScriptingAccess.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequencerScriptingRangeExtensions)

bool USequencerScriptingRangeExtensions::HasStart(const FSequencerScriptingRange& Range)
{
	return Range.bHasStart;
}

bool USequencerScriptingRangeExtensions::HasEnd(const FSequencerScriptingRange& Range)
{
	return Range.bHasEnd;
}

void USequencerScriptingRangeExtensions::RemoveStart(FSequencerScriptingRange& Range)
{
	Range.bHasStart = false;
	Range.InclusiveStart = TNumericLimits<int32>::Lowest();
}

void USequencerScriptingRangeExtensions::RemoveEnd(FSequencerScriptingRange& Range)
{
	Range.bHasEnd = false;
	Range.ExclusiveEnd = TNumericLimits<int32>::Max();
}

namespace
{
	bool CheckRangeHasFrameRate(const FSequencerScriptingRange& Range)
	{
		if (!Range.HasFrameRate())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("This range has no frame rate, so its frames cannot be converted to seconds"));
			return false;
		}
		return true;
	}
}

float USequencerScriptingRangeExtensions::GetStartSeconds(const FSequencerScriptingRange& Range)
{
	return CheckRangeHasFrameRate(Range) ? FFrameTime(Range.InclusiveStart) / Range.InternalRate : 0.f;
}

float USequencerScriptingRangeExtensions::GetEndSeconds(const FSequencerScriptingRange& Range)
{
	return CheckRangeHasFrameRate(Range) ? FFrameTime(Range.ExclusiveEnd) / Range.InternalRate : 0.f;
}

void USequencerScriptingRangeExtensions::SetStartSeconds(FSequencerScriptingRange& InRange, float Start)
{
	if (!InRange.HasFrameRate())
	{
		InRange.InternalRate = FSequencerScriptingRange::GetSecondsFrameRate();
	}
	InRange.bHasStart = true;
	InRange.InclusiveStart = (Start * InRange.InternalRate).FloorToFrame().Value;
}

void USequencerScriptingRangeExtensions::SetEndSeconds(FSequencerScriptingRange& InRange, float End)
{
	if (!InRange.HasFrameRate())
	{
		InRange.InternalRate = FSequencerScriptingRange::GetSecondsFrameRate();
	}
	InRange.bHasEnd = true;
	InRange.ExclusiveEnd = (End * InRange.InternalRate).CeilToFrame().Value;
}

int32 USequencerScriptingRangeExtensions::GetStartFrame(const FSequencerScriptingRange& Range)
{
	return Range.InclusiveStart;
}

int32 USequencerScriptingRangeExtensions::GetEndFrame(const FSequencerScriptingRange& Range)
{
	return Range.ExclusiveEnd;
}

void USequencerScriptingRangeExtensions::SetStartFrame(FSequencerScriptingRange& Range, int32 Start)
{
	Range.bHasStart = true;
	Range.InclusiveStart = Start;
}

void USequencerScriptingRangeExtensions::SetEndFrame(FSequencerScriptingRange& Range, int32 End)
{
	Range.bHasEnd = true;
	Range.ExclusiveEnd = End;
}
