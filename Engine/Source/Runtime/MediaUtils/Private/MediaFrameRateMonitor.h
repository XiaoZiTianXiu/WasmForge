// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/RingBuffer.h"
#include "CoreGlobals.h"
#include "CoreTypes.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"

#include <atomic>

/**
 * Measures the rate at which video frames are actually delivered, how many frames were produced but never shown, and how
 * often a new frame was needed but unavailable.
 *
 * A media source's nominal frame rate says nothing about whether playback keeps up, so the delivered frames are the ones
 * that reached a consumer rather than the frames the source contains.
 *
 * The values cover the last WindowSeconds and are republished every RefreshSeconds: often enough to follow playback, not
 * so often that an overlay flickers. The frame rate is the number of intervals between the deliveries in the window over
 * the time they span, so it is right a few frames after playback starts, and does not read low from the window ending
 * between two deliveries.
 *
 * A frame is dropped when the player did not have it ready in time, not when the engine runs slower than the media: an
 * engine frame can only show one of the frames its time covers, and the others show as a delivered rate below the
 * source's instead.
 *
 * Counts on the game thread only, and ignores calls from other threads: the media clock also ticks from the loading
 * screen's thread, which is not measured. A cumulative dropped count that grew meanwhile is taken as the new reference,
 * and a Reset from another thread applies at the next call on the game thread.
 */
class FMediaFrameRateMonitor
{
public:
	/** A clock in seconds, like FPlatformTime::Seconds. */
	using FClock = double (*)();

	/** Length of time the published values cover: long enough that 24 fps content gives a steady rate. */
	static constexpr double WindowSeconds = 1.0;

	/** How often the published values change. */
	static constexpr double RefreshSeconds = 0.25;

	/** The fewest frame durations a frame stays current, at the play rate, before IsFrameExpired. Also how many average intervals without a delivery are a stall. */
	static constexpr double FrameExpirySlack = 1.5;

	/**
	 * @param InClock The clock to measure with. Tests pass a clock they control.
	 */
	explicit FMediaFrameRateMonitor(FClock InClock = &FPlatformTime::Seconds)
		: Clock(InClock)
	{
		Reset();
	}

	/**
	 * Counts one frame that reached a consumer.
	 *
	 * @param InFrameSeconds Media time the frame covers, for IsFrameExpired. 0 if unknown.
	 */
	void CountFrame(double InFrameSeconds = 0.0)
	{
		if (BeginGameThreadCall())
		{
			CountFrameAt(Clock(), InFrameSeconds);
		}
	}

	/**
	 * Keeps the last counted frame current for its whole duration from now, and restarts the window HasMeasuredWindow waits
	 * for. Call while playback is paused.
	 */
	void RenewFrame()
	{
		if (BeginGameThreadCall())
		{
			FrameStartTime = Clock();
			PauseTime = FrameStartTime;
		}
	}

	/**
	 * Records that the caller judged the current frame itself this engine frame, counting any starvation it found, so
	 * IsFrameExpired does not report it again until the next Update. Also renews the frame.
	 */
	void CheckFrame()
	{
		if (BeginGameThreadCall())
		{
			FrameStartTime = Clock();
			bIsFrameChecked = true;
		}
	}

	/**
	 * Whether the last counted frame has outlived its duration at the play rate plus one engine frame, and at least
	 * FrameExpirySlack durations: a frame that arrives just after an engine frame is only seen at the next one. False if
	 * its duration is unknown, at a zero rate, or if a frame was counted or checked since the last Update.
	 *
	 * @param InRate The current play rate, so a rate change since the frame was counted applies right away.
	 */
	bool IsFrameExpired(float InRate) const
	{
		const double Rate = FMath::Abs(static_cast<double>(InRate));
		if (!IsInGameThread() || bIsFrameChecked || (FrameSeconds <= 0.0) || (Rate <= 0.0))
		{
			return false;
		}
		const double FrameClockSeconds = FrameSeconds / Rate;
		return Clock() > FrameStartTime + FMath::Max(FrameClockSeconds * FrameExpirySlack, FrameClockSeconds + EngineFrameSeconds);
	}

	/**
	 * Counts frames that were not shown, ex: discarded because their time had already passed, or never loaded in time. The
	 * next Update leaves out the ones the engine frame covered beyond the one it showed.
	 * Ignored until the first frame is counted: frames discarded while playback starts are preroll, not a delivery failure.
	 */
	void CountDroppedFrames(uint32 InNumFrames)
	{
		if (BeginGameThreadCall() && bHasCountedFrame)
		{
			NumPendingDroppedFrames += InNumFrames;
		}
	}

	/**
	 * Counts the frames a cumulative dropped count gained since the last call or Reset, ex: a count other code reads too, so
	 * it is never cleared. A count that went down was replaced, ex: by a player's new sample queue, and is only taken as the
	 * new reference.
	 *
	 * @param InNumDroppedFrames The cumulative count now.
	 * @param bInCountIncrease False to only take InNumDroppedFrames as the new reference, ex: while seeking, when the
	 *                         discarded frames belong to the old position.
	 */
	void CountCumulativeDroppedFrames(uint32 InNumDroppedFrames, bool bInCountIncrease = true)
	{
		if (!BeginGameThreadCall())
		{
			bWasTickedOffGameThread = true;
			return;
		}
		if (bWasTickedOffGameThread.exchange(false))
		{
			bInCountIncrease = false;
			bHasShownFramesReference = false;

			// Nothing was observed meanwhile, so the frame on screen and the measured window start again, as after a pause.
			FrameStartTime = Clock();
			PauseTime = FrameStartTime;
		}
		if (bInCountIncrease && InNumDroppedFrames >= LastCumulativeDroppedFrames)
		{
			CountDroppedFrames(InNumDroppedFrames - LastCumulativeDroppedFrames);
		}
		LastCumulativeDroppedFrames = InNumDroppedFrames;
	}

	/**
	 * Counts the frames a cumulative count of shown frames gained since the last call or Reset, as delivered frames, for a
	 * player whose samples are placeholders it fills in at render time: its samples are then not frames. The first call
	 * after a Reset, or after calls from another thread, only takes the count as the reference.
	 *
	 * @param InNumShownFrames The cumulative count now.
	 * @param InFrameSeconds Media time a frame covers, for IsFrameExpired. 0 if unknown.
	 */
	void CountCumulativeShownFrames(uint32 InNumShownFrames, double InFrameSeconds)
	{
		if (!BeginGameThreadCall())
		{
			return;
		}
		const double Now = Clock();
		if (bHasShownFramesReference && InNumShownFrames > LastCumulativeShownFrames)
		{
			// The count can gain several frames between two calls, ex: the render thread caught up. They were shown since the
			// last call, so they are spread over that time rather than all counted now. Bounded: a count that jumped, ex:
			// after a long stall, is not worth one entry per frame.
			const uint32 NumNewFrames = FMath::Min<uint32>(InNumShownFrames - LastCumulativeShownFrames, MaxFramesPerCount);
			const double Interval = (Now - LastShownFramesCallTime) / NumNewFrames;
			for (uint32 Index = 1; Index <= NumNewFrames; ++Index)
			{
				CountFrameAt(LastShownFramesCallTime + Interval * Index, InFrameSeconds);
			}
		}
		LastCumulativeShownFrames = InNumShownFrames;
		LastShownFramesCallTime = Now;
		bHasShownFramesReference = true;
	}

	/**
	 * Counts one interval in which a new frame was needed and none was available.
	 * Ignored until the first frame is counted: there is nothing on screen to go stale while playback starts.
	 *
	 * Callers must not count an already delivered frame that is still valid: that is the normal state whenever the engine
	 * runs faster than the media, and counting it would report constant starvation during healthy playback.
	 */
	void CountStarvedFrame()
	{
		if (BeginGameThreadCall() && bHasCountedFrame)
		{
			StarvedFrameTimes.Add(Clock());
			++TotalStarvedFrames;
		}
	}

	/**
	 * Counts the frames dropped this engine frame, and republishes the values if RefreshSeconds passed since they last
	 * changed. Call once per engine frame.
	 *
	 * @param InEngineFrameMediaSeconds Media time the engine frame covered: its duration times the absolute play rate.
	 * @param InSourceFrameSeconds Duration of a frame of the source, which dropped frames are counted in. 0 if unknown, to
	 *                             use the last counted frame's duration.
	 * @return True if the published values were just refreshed.
	 */
	bool Update(double InEngineFrameMediaSeconds, double InSourceFrameSeconds = 0.0)
	{
		if (!BeginGameThreadCall())
		{
			return false;
		}

		bIsFrameChecked = false;
		const double Now = Clock();
		if (LastUpdateTime > 0.0)
		{
			EngineFrameSeconds = Now - LastUpdateTime;
		}
		LastUpdateTime = Now;
		CommitDroppedFrames(Now, InEngineFrameMediaSeconds, (InSourceFrameSeconds > 0.0) ? InSourceFrameSeconds : FrameSeconds);

		if (Now - LastRefreshTime < RefreshSeconds)
		{
			return false;
		}
		LastRefreshTime = Now;

		PruneBefore(Now - WindowSeconds);

		FrameRate = 0.0f;
		if (FrameTimes.Num() >= 2)
		{
			const double FirstFrameTime = FrameTimes.First();
			const double LastFrameTime = FrameTimes.Last();
			const double NumIntervals = static_cast<double>(FrameTimes.Num() - 1);

			// While deliveries keep their pace, the window ends at the last one. A gap longer than a slow interval since then
			// is a stall, and counts, so the rate falls as soon as frames stop coming, down to zero after a whole window.
			const double AverageInterval = (LastFrameTime - FirstFrameTime) / NumIntervals;
			const double Gap = Now - LastFrameTime;
			if (Gap <= FMath::Max(WindowSeconds, AverageInterval * FrameExpirySlack))
			{
				const double EndTime = (Gap > AverageInterval * FrameExpirySlack) ? Now : LastFrameTime;
				if (EndTime > FirstFrameTime)
				{
					FrameRate = static_cast<float>(NumIntervals / (EndTime - FirstFrameTime));
				}
			}
		}

		NumDroppedFrames = 0;
		for (int32 Index = 0; Index < DroppedFrameEvents.Num(); ++Index)
		{
			NumDroppedFrames += DroppedFrameEvents[Index].NumFrames;
		}
		NumStarvedFrames = static_cast<uint32>(StarvedFrameTimes.Num());

		return true;
	}

	/**
	 * Clears all state, including the totals.
	 *
	 * Call on open, close, seek and flush: frames discarded by a seek are not a delivery failure.
	 *
	 * @param InNumDroppedFrames The cumulative dropped count now, for CountCumulativeDroppedFrames.
	 */
	void Reset(uint32 InNumDroppedFrames = 0)
	{
		if (!IsInGameThread())
		{
			// The cumulative dropped count it passes is taken as the reference at the next game thread call instead.
			bWasTickedOffGameThread = true;
			bIsResetPending = true;
			return;
		}

		ResetTime = Clock();
		LastRefreshTime = ResetTime;
		PauseTime = ResetTime;
		NumPendingDroppedFrames = 0;
		bWasTickedOffGameThread = false;
		bHasShownFramesReference = false;
		LastCumulativeShownFrames = 0;
		FrameTimes.Empty();
		DroppedFrameEvents.Empty();
		StarvedFrameTimes.Empty();
		FrameRate = 0.0f;
		NumDroppedFrames = 0;
		NumStarvedFrames = 0;
		TotalDroppedFrames = 0;
		TotalStarvedFrames = 0;
		bHasCountedFrame = false;
		FrameSeconds = 0.0;
		FrameStartTime = 0.0;
		bIsFrameChecked = false;
		LastUpdateTime = 0.0;
		EngineFrameSeconds = 0.0;
		LastCumulativeDroppedFrames = InNumDroppedFrames;
	}

	/**
	 * Delivered frame rate over the last WindowSeconds, or over the last two deliveries when they are further apart, in
	 * frames per second. Zero until two frames are delivered, and once none came for a whole window, or for longer than
	 * FrameExpirySlack times the interval between the last two.
	 */
	float GetFrameRate() const
	{
		return FrameRate;
	}

	/** Whether a frame was counted since the last Reset. */
	bool HasCountedFrame() const
	{
		return bHasCountedFrame;
	}

	/**
	 * Whether a whole window passed since the last Reset or pause, so a zero frame rate means nothing was delivered rather
	 * than that playback just started or resumed.
	 */
	bool HasMeasuredWindow() const
	{
		return LastRefreshTime - FMath::Max(ResetTime, PauseTime) >= WindowSeconds;
	}

	/** Frames the player did not have ready in time, during the last WindowSeconds. */
	uint32 GetNumDroppedFrames() const
	{
		return NumDroppedFrames;
	}

	/** Frames the player did not have ready in time, since the last Reset. */
	uint64 GetTotalDroppedFrames() const
	{
		return TotalDroppedFrames;
	}

	/** Frames needed but unavailable during the last WindowSeconds. */
	uint32 GetNumStarvedFrames() const
	{
		return NumStarvedFrames;
	}

	/** Frames needed but unavailable since the last Reset. */
	uint64 GetTotalStarvedFrames() const
	{
		return TotalStarvedFrames;
	}

private:
	/** Frames dropped at once, ex: in one engine frame. */
	struct FDroppedFrameEvent
	{
		/** Clock time they were counted at. */
		double Time;

		/** How many frames were dropped. */
		uint32 NumFrames;
	};

	/** Counts one delivered frame at InTime, a clock time not older than the frames already counted. */
	void CountFrameAt(double InTime, double InFrameSeconds)
	{
		FrameTimes.Add(InTime);
		PruneBefore(Clock() - WindowSeconds);
		bHasCountedFrame = true;
		// Delivered this engine frame, so not starved in it, however long the engine frame takes.
		bIsFrameChecked = true;
		FrameSeconds = InFrameSeconds;
		FrameStartTime = InTime;
	}

	/** Whether the caller is on the game thread, the only one that counts. Applies a Reset requested from another thread first. */
	bool BeginGameThreadCall()
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (bIsResetPending.exchange(false))
		{
			Reset();
			bWasTickedOffGameThread = true;
		}
		return true;
	}

	/**
	 * Records the frames dropped this engine frame, minus the ones its time can span beyond the one it showed. When the engine
	 * is slower than the media, a frame that was late by one is then not told apart from one the engine frame skipped.
	 */
	void CommitDroppedFrames(double InNow, double InEngineFrameMediaSeconds, double InSourceFrameSeconds)
	{
		uint32 NumAllowedFrames = 0;
		if (InSourceFrameSeconds > 0.0)
		{
			// A small tolerance, so an engine frame exactly as long as a whole number of video frames spans no extra one.
			const int64 NumSpannedFrames = FMath::CeilToInt64(InEngineFrameMediaSeconds / InSourceFrameSeconds - 1e-3);
			NumAllowedFrames = static_cast<uint32>(FMath::Clamp<int64>(NumSpannedFrames - 1, 0, NumPendingDroppedFrames));
		}

		const uint32 NumDroppedNow = NumPendingDroppedFrames - NumAllowedFrames;
		NumPendingDroppedFrames = 0;
		if (NumDroppedNow > 0)
		{
			DroppedFrameEvents.Add({ InNow, NumDroppedNow });
			TotalDroppedFrames += NumDroppedNow;
		}
	}

	/**
	 * Forgets the deliveries, drops and starvations counted before InTime, except the last two deliveries: they give the rate
	 * of playback slower than one frame per window.
	 */
	void PruneBefore(double InTime)
	{
		while (FrameTimes.Num() > 2 && FrameTimes.First() < InTime)
		{
			FrameTimes.PopFront();
		}
		while (!DroppedFrameEvents.IsEmpty() && DroppedFrameEvents.First().Time < InTime)
		{
			DroppedFrameEvents.PopFront();
		}
		while (!StarvedFrameTimes.IsEmpty() && StarvedFrameTimes.First() < InTime)
		{
			StarvedFrameTimes.PopFront();
		}
	}

	/** The clock everything is timed with. */
	FClock Clock;

	/** Clock time of the last Reset. */
	double ResetTime = 0.0;

	/** Clock time playback was last paused, see RenewFrame, or of the last Reset. */
	double PauseTime = 0.0;

	/** Clock time the published values were last refreshed, or of the last Reset. */
	double LastRefreshTime = 0.0;

	/** Clock times of the deliveries in the last WindowSeconds, and at least the last two, oldest first. */
	TRingBuffer<double> FrameTimes;

	/** Whether CountCumulativeDroppedFrames or Reset was called on another thread since the last call on the game thread. */
	std::atomic<bool> bWasTickedOffGameThread = false;

	/** Whether Reset was called on another thread, to apply at the next call on the game thread. */
	std::atomic<bool> bIsResetPending = false;

	/** Frames counted as dropped this engine frame, before Update leaves out the ones the engine frame covered. */
	uint32 NumPendingDroppedFrames = 0;

	/** The drops in the last WindowSeconds, oldest first. */
	TRingBuffer<FDroppedFrameEvent> DroppedFrameEvents;

	/** Clock times of the starved frames in the last WindowSeconds, oldest first. */
	TRingBuffer<double> StarvedFrameTimes;

	/** Delivered frame rate at the last refresh. */
	float FrameRate = 0.0f;

	/** Dropped frames in the window at the last refresh. */
	uint32 NumDroppedFrames = 0;

	/** Starved frames in the window at the last refresh. */
	uint32 NumStarvedFrames = 0;

	/** Dropped frames since the last Reset. */
	uint64 TotalDroppedFrames = 0;

	/** Starved frames since the last Reset. */
	uint64 TotalStarvedFrames = 0;

	/** Whether a frame was delivered since the last Reset. Dropped and starved frames are only counted after one. */
	bool bHasCountedFrame = false;

	/** Media time the last counted frame covers, in seconds, or 0 if unknown. */
	double FrameSeconds = 0.0;

	/** Clock time the last counted frame was counted or last renewed. */
	double FrameStartTime = 0.0;

	/** Whether CheckFrame was called since the last Update. */
	bool bIsFrameChecked = false;

	/** Clock time of the last Update, or 0 before the first one since Reset. */
	double LastUpdateTime = 0.0;

	/** Clock time between the last two Update calls: the last engine frame's duration, or 0 if unknown. */
	double EngineFrameSeconds = 0.0;

	/** The cumulative dropped count at the last CountCumulativeDroppedFrames or Reset. */
	uint32 LastCumulativeDroppedFrames = 0;

	/** Most frames one CountCumulativeShownFrames call counts. */
	static constexpr uint32 MaxFramesPerCount = 240;

	/** The cumulative shown count at the last CountCumulativeShownFrames, if bHasShownFramesReference. */
	uint32 LastCumulativeShownFrames = 0;

	/** Whether LastCumulativeShownFrames is a reference to count from. */
	bool bHasShownFramesReference = false;

	/** Clock time of the last CountCumulativeShownFrames call, if bHasShownFramesReference. */
	double LastShownFramesCallTime = 0.0;
};
