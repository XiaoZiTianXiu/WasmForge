// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"

/**
 * How smoothly a video plays: the pictures actually shown over the last second of playback, the longest wait
 * for a new one, and the frames jumped over. Fed every tick with the player's time, which is the time of the
 * frame on screen (FMediaPlayerFacade::GetTime), so a picture that is late shows as a wait. The punch's
 * FUnrealCanvasPunchFrameMeter (UnrealCanvasBridge) is the same code, kept apart until the port lands in Main.
 */
class FUnrealCanvasFrameMeter
{
public:
	/**
	 * Every tick. `PictureTicks` is the player's time, `bPlaying` whether the picture should be moving, and
	 * `FrameSeconds` the video's frame duration (0 when unknown). True when this tick ended a hitch: a wait for
	 * a new picture longer than two frames.
	 */
	bool Tick(const int64 PictureTicks, const bool bPlaying, const double FrameSeconds)
	{
		const double Now = FPlatformTime::Seconds();
		// The editor's own ticks while waiting, to tell a stalled editor from a picture that did not arrive.
		if (LastTickAt > 0.0)
		{
			LongestTickWaiting = FMath::Max(LongestTickWaiting, Now - LastTickAt);
		}
		LastTickAt = Now;
		++TicksWaiting;
		if (!bPlaying)
		{
			Reset();
			return false;
		}
		if (LastTicks < 0)
		{
			LastTicks = PictureTicks;
			LastShownAt = Now;
			StartedAt = Now;
			return false;
		}

		bool bHitch = false;
		if (PictureTicks != LastTicks)
		{
			const double Gap = Now - LastShownAt;
			int32 Skipped = 0;
			// Forward only: a loop or a seek back is not a skip.
			if (FrameSeconds > 0.0 && PictureTicks > LastTicks)
			{
				const int64 Frames = FMath::RoundToInt64(
					static_cast<double>(PictureTicks - LastTicks) / (FrameSeconds * ETimespan::TicksPerSecond));
				Skipped = static_cast<int32>(FMath::Clamp<int64>(Frames - 1, 0, 1000));
			}
			Shown.Add({Now, Gap, Skipped});
			bHitch = FrameSeconds > 0.0 && Gap > 2.0 * FrameSeconds;
			LastGap = Gap;
			LastSkipped = Skipped;
			LastGapTicks = TicksWaiting;
			LastGapLongestTick = LongestTickWaiting;
			TicksWaiting = 0;
			LongestTickWaiting = 0.0;
			LastTicks = PictureTicks;
			LastShownAt = Now;
		}
		Shown.RemoveAll([Now](const FShown& S) { return Now - S.At > 1.0; });
		return bHitch;
	}

	void Reset()
	{
		Shown.Reset();
		LastTicks = -1;
		TicksWaiting = 0;
		LongestTickWaiting = 0.0;
	}

	/** How long the picture has been waiting for its next frame, 0 when not playing. */
	double GetCurrentWaitSeconds() const { return LastTicks >= 0 ? FPlatformTime::Seconds() - LastShownAt : 0.0; }

	/** Whether there is a measurement: playing, for at least a moment. */
	bool IsMeasuring() const { return LastTicks >= 0 && FPlatformTime::Seconds() - StartedAt > 0.25; }

	/** Pictures shown in the last second (over the time played, in the first second). */
	float GetShownFps() const
	{
		const double Span = FMath::Min(1.0, FPlatformTime::Seconds() - StartedAt);
		return Span > 0.0 ? static_cast<float>(Shown.Num() / Span) : 0.f;
	}

	/** The longest wait for a new picture in the last second, the wait in progress included, in milliseconds. */
	int32 GetWorstGapMs() const
	{
		double Worst = LastTicks >= 0 ? FPlatformTime::Seconds() - LastShownAt : 0.0;
		for (const FShown& S : Shown)
		{
			Worst = FMath::Max(Worst, S.Gap);
		}
		return FMath::RoundToInt32(Worst * 1000.0);
	}

	/** Frames jumped over in the last second. */
	int32 GetSkippedFrames() const
	{
		int32 Total = 0;
		for (const FShown& S : Shown)
		{
			Total += S.Skipped;
		}
		return Total;
	}

	/** The wait that ended the last hitch, and the frames it jumped over, for its log line. */
	double GetLastGapSeconds() const { return LastGap; }
	int32 GetLastSkipped() const { return LastSkipped; }

	/** The editor ticks during the last hitch, and the longest of them. */
	int32 GetLastGapTicks() const { return LastGapTicks; }
	double GetLastGapLongestTickSeconds() const { return LastGapLongestTick; }

private:
	struct FShown
	{
		double At;
		double Gap;
		int32 Skipped;
	};

	TArray<FShown> Shown;
	int64 LastTicks = -1;
	double LastShownAt = 0.0;
	double StartedAt = 0.0;
	double LastGap = 0.0;
	int32 LastSkipped = 0;
	double LastTickAt = 0.0;
	int32 TicksWaiting = 0;
	double LongestTickWaiting = 0.0;
	int32 LastGapTicks = 0;
	double LastGapLongestTick = 0.0;
};
