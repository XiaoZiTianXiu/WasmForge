// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDITimecode.h"

#include "Misc/FrameRate.h"
#include "Misc/Timecode.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Timespan.h"

namespace UE::NDIMedia
{
	int64 ToNDITimecode(const FTimecode& InTimecode, const FFrameRate& InFrameRate)
	{
		// Handling drop frame logic is too troublesome. Using engine types to do it.
		if (InTimecode.bDropFrameFormat)
		{
			// Remark: Potential overflow conditions.
			// 1- converts to frames stored as int32. Overflow frequency at 60 fps: ~414 days.
			// 2- converts frames to seconds as double, which can only keep nano-second precision for a week. (source: https://randomascii.wordpress.com/2012/02/13/dont-store-that-in-a-float/)
			const FTimespan TimeSpan = InTimecode.ToTimespan(InFrameRate);

			// Ticks are defined as 100 ns so it matches with NDI's timecode tick.
			static_assert(ETimespan::NanosecondsPerTick == 100);
			return TimeSpan.GetTicks();
		}
		else
		{
			// Our own implementation.
			// Doesn't depend on engine types to avoid issues with change of ticks definitions.
			static const int64 NanosecondsPerTick = 100;		// NDI tick is 100 ns.
			static const int64 TicksPerSecond = 1000000000 / NanosecondsPerTick;
			static const int64 TicksPerMinute = TicksPerSecond * 60;
			static const int64 TicksPerHour = TicksPerMinute * 60;

			const double FramesPerSecond = InFrameRate.AsDecimal();
			const int64 TicksPerFrame = static_cast<int64>(static_cast<double>(TicksPerSecond) / FramesPerSecond);

			return InTimecode.Frames * TicksPerFrame
				+ InTimecode.Seconds * TicksPerSecond
				+ InTimecode.Minutes * TicksPerMinute
				+ InTimecode.Hours * TicksPerHour;
		}
	}

	TOptional<FTimecode> FromNDITimecode(int64 InNDITimecode, const FFrameRate& InFrameRate, bool bInDropFrame)
	{
		// NDIlib_send_timecode_synthesize, kept out of this header so it does not need the NDI headers.
		if (InNDITimecode == TNumericLimits<int64>::Max() || !InFrameRate.IsValid() || InFrameRate.Numerator <= 0)
		{
			return {};
		}

		// The inverse of ToNDITimecode, from the time of day, so a negative timecode counts back from midnight. Rounding
		// carries into the next second or day, so the end of the day rolls over to midnight rather than reading 24:00:00:00.
		static_assert(ETimespan::NanosecondsPerTick == 100);
		const int64 TicksOfDay = ((InNDITimecode % ETimespan::TicksPerDay) + ETimespan::TicksPerDay) % ETimespan::TicksPerDay;

		if (bInDropFrame && FTimecode::IsDropFormatTimecodeSupported(InFrameRate))
		{
			const int64 FramesPerDay = FMath::Max<int64>(FTimecode(24, 0, 0, 0, true).ToFrameNumber(InFrameRate).Value, 1);
			const int64 Frames = FMath::RoundToInt64(FTimespan(TicksOfDay).GetTotalSeconds() * InFrameRate.AsDecimal()) % FramesPerDay;
			return FTimecode::FromFrameNumber(FFrameNumber(static_cast<int32>(Frames)), InFrameRate, true);
		}

		// Whole seconds are real seconds, and only the frames within a second use the frame duration.
		const int64 TicksPerFrame = FMath::Max<int64>(static_cast<int64>(static_cast<double>(ETimespan::TicksPerSecond) / InFrameRate.AsDecimal()), 1);
		int64 Seconds = TicksOfDay / ETimespan::TicksPerSecond;
		int64 Frames = FMath::RoundToInt64(static_cast<double>(TicksOfDay % ETimespan::TicksPerSecond) / static_cast<double>(TicksPerFrame));
		if (Frames >= FMath::CeilToInt64(InFrameRate.AsDecimal()))
		{
			Frames = 0;
			Seconds = (Seconds + 1) % (ETimespan::TicksPerDay / ETimespan::TicksPerSecond);
		}
		return FTimecode(static_cast<int32>(Seconds / 3600), static_cast<int32>((Seconds / 60) % 60), static_cast<int32>(Seconds % 60), static_cast<int32>(Frames), false);
	}

	TOptional<FTimecode> FromNDITimecode(int64 InNDITimecode, const FFrameRate& InFrameRate)
	{
		// As the engine uses it, so the timecodes Unreal sent come back in the same format.
		return FromNDITimecode(InNDITimecode, InFrameRate, FTimecode::UseDropFormatTimecode(InFrameRate));
	}
}
