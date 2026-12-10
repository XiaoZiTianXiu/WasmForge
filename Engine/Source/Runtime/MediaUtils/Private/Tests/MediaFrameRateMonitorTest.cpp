// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Async/Async.h"
#include "HAL/PlatformProcess.h"
#include "MediaFrameRateMonitor.h"


namespace UE::MediaUtils::Tests::FrameRateMonitor
{
	/** The test's clock, so time only moves when the test says so. */
	double FakeSeconds = 0.0;

	double GetFakeSeconds()
	{
		return FakeSeconds;
	}

	constexpr double EngineFrameSeconds = 1.0 / 60.0;
	constexpr double VideoFrameSeconds = 1.0 / 30.0;

	/** Long enough to always include a refresh, whatever the engine frame the last one happened on. */
	constexpr double UntilNextRefreshSeconds = FMediaFrameRateMonitor::RefreshSeconds + 2.0 * EngineFrameSeconds;

	/** Media time of the simulated 30 fps clip, and the last of its frames that was due. */
	double MediaSeconds = 0.0;
	int64 LastVideoFrame = -1;

	/**
	 * Runs engine frames for InSeconds while a 30 fps clip plays at InRate. With bInDeliver, each engine frame delivers the
	 * frame due at its time, and reports the ones it passed over as dropped, as a player does; without, playback stalls.
	 */
	void Play(FMediaFrameRateMonitor& Monitor, double InSeconds, bool bInDeliver, double InEngineFrameSeconds = EngineFrameSeconds, double InRate = 1.0)
	{
		const int32 NumEngineFrames = FMath::RoundToInt(InSeconds / InEngineFrameSeconds);
		for (int32 EngineFrame = 0; EngineFrame < NumEngineFrames; ++EngineFrame)
		{
			FakeSeconds += InEngineFrameSeconds;
			MediaSeconds += InEngineFrameSeconds * InRate;
			const int64 VideoFrame = FMath::FloorToInt64(MediaSeconds / VideoFrameSeconds + 1e-6);
			if (bInDeliver && VideoFrame > LastVideoFrame)
			{
				if (LastVideoFrame >= 0)
				{
					Monitor.CountDroppedFrames(static_cast<uint32>(VideoFrame - LastVideoFrame - 1));
				}
				Monitor.CountFrame(VideoFrameSeconds);
			}
			LastVideoFrame = VideoFrame;
			Monitor.Update(InEngineFrameSeconds * InRate);
		}
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaFrameRateMonitorTest, "System.Media.Utils.FrameRateMonitor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FMediaFrameRateMonitorTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaUtils::Tests::FrameRateMonitor;

	// The first engine frame plays the clip from its start, so its frames come at a steady pace from the first one.
	FakeSeconds = 1000.0;
	MediaSeconds = -EngineFrameSeconds;
	LastVideoFrame = -1;
	FMediaFrameRateMonitor Monitor(&GetFakeSeconds);

	// Until a frame is delivered, playback is still starting: nothing is dropped or starved yet.
	Monitor.CountDroppedFrames(3);
	Monitor.CountStarvedFrame();
	Monitor.Update(EngineFrameSeconds);
	TestEqual(TEXT("Frames dropped before the first delivery are not counted"), Monitor.GetTotalDroppedFrames(), uint64(0));
	TestEqual(TEXT("Frames starved before the first delivery are not counted"), Monitor.GetTotalStarvedFrames(), uint64(0));

	// The values refresh every RefreshSeconds, and the rate is right as soon as a few frames are in.
	FakeSeconds += 0.1;
	TestFalse(TEXT("Nothing is refreshed before RefreshSeconds"), Monitor.Update(EngineFrameSeconds));
	Play(Monitor, FMediaFrameRateMonitor::RefreshSeconds, true);
	TestNearlyEqual(TEXT("The first refresh already has the delivered rate"), Monitor.GetFrameRate(), 30.0f, 0.01f);
	TestFalse(TEXT("A zero rate would not mean anything yet"), Monitor.HasMeasuredWindow());
	FakeSeconds += EngineFrameSeconds;
	TestFalse(TEXT("The next engine frame refreshes nothing"), Monitor.Update(EngineFrameSeconds));

	Play(Monitor, 2.0, true);
	TestNearlyEqual(TEXT("Steady playback reads the source rate, not just under it"), Monitor.GetFrameRate(), 30.0f, 0.01f);
	TestTrue(TEXT("A whole window has been measured"), Monitor.HasMeasuredWindow());
	TestEqual(TEXT("Steady playback drops nothing"), Monitor.GetTotalDroppedFrames(), uint64(0));

	// Drops and starvations count in the window for one second, and in the totals for good.
	Monitor.CountDroppedFrames(2);
	Monitor.CountStarvedFrame();
	TestEqual(TEXT("The starved total counts right away"), Monitor.GetTotalStarvedFrames(), uint64(1));
	Monitor.Update(EngineFrameSeconds);
	TestEqual(TEXT("The dropped total counts at the end of the engine frame"), Monitor.GetTotalDroppedFrames(), uint64(2));
	Play(Monitor, UntilNextRefreshSeconds, true);
	TestEqual(TEXT("The window's dropped frames are published at the next refresh"), Monitor.GetNumDroppedFrames(), uint32(2));
	TestEqual(TEXT("The window's starved frames are published at the next refresh"), Monitor.GetNumStarvedFrames(), uint32(1));
	Play(Monitor, FMediaFrameRateMonitor::WindowSeconds + UntilNextRefreshSeconds, true);
	TestEqual(TEXT("Dropped frames leave the window after WindowSeconds"), Monitor.GetNumDroppedFrames(), uint32(0));
	TestEqual(TEXT("Starved frames leave the window after WindowSeconds"), Monitor.GetNumStarvedFrames(), uint32(0));
	TestEqual(TEXT("The dropped total stays"), Monitor.GetTotalDroppedFrames(), uint64(2));
	TestEqual(TEXT("The starved total stays"), Monitor.GetTotalStarvedFrames(), uint64(1));

	// An engine frame shows one video frame: the others its time covers are not dropped, they lower the delivered rate.
	Play(Monitor, 2.0, true, 0.25);
	TestNearlyEqual(TEXT("A 4 Hz engine delivers 4 fps"), Monitor.GetFrameRate(), 4.0f, 0.01f);
	TestEqual(TEXT("A 4 Hz engine drops nothing"), Monitor.GetTotalDroppedFrames(), uint64(2));
	Play(Monitor, 4.0, true, 1.0 / 29.5);
	TestEqual(TEXT("An engine just slower than the media drops nothing"), Monitor.GetTotalDroppedFrames(), uint64(2));
	Play(Monitor, 1.0, true, 1.0 / 30.0, 2.0);
	TestEqual(TEXT("Playing at 2x on a 30 Hz engine drops nothing"), Monitor.GetTotalDroppedFrames(), uint64(2));
	Monitor.CountDroppedFrames(1);
	Play(Monitor, EngineFrameSeconds, true);
	TestEqual(TEXT("A frame not ready in time still counts at 60 Hz"), Monitor.GetTotalDroppedFrames(), uint64(3));

	// Drops are counted in source frames, even when the delivered sample spans two of them, ex: ImgMedia skipping frames.
	FakeSeconds += 1.0 / 15.0;
	Monitor.CountFrame(2.0 * VideoFrameSeconds);
	Monitor.CountDroppedFrames(1);
	Monitor.Update(1.0 / 15.0, VideoFrameSeconds);
	TestEqual(TEXT("A 15 Hz engine showing every other frame of a 30 fps source drops nothing"), Monitor.GetTotalDroppedFrames(), uint64(3));

	// Playback slower than one frame per window still reads its rate.
	Play(Monitor, 5.0, true, EngineFrameSeconds, 0.04);
	TestNearlyEqual(TEXT("0.04x playback delivers 1.2 fps"), Monitor.GetFrameRate(), 1.2f, 0.05f);
	Play(Monitor, 8.0, true, EngineFrameSeconds, 0.02);
	TestNearlyEqual(TEXT("0.02x playback, frames further apart than a window, delivers 0.6 fps"), Monitor.GetFrameRate(), 0.6f, 0.05f);

	// A stall shows within two refreshes, and the rate reaches zero after a whole window without a delivery.
	Play(Monitor, 2.0, true);
	Play(Monitor, 2.0 * FMediaFrameRateMonitor::RefreshSeconds, false);
	TestTrue(TEXT("The rate falls as soon as frames stop coming, before a whole window"), Monitor.GetFrameRate() > 0.0f && Monitor.GetFrameRate() < 25.0f);
	Play(Monitor, FMediaFrameRateMonitor::WindowSeconds + UntilNextRefreshSeconds, false);
	TestEqual(TEXT("No delivery for a whole window reads zero"), Monitor.GetFrameRate(), 0.0f);
	Play(Monitor, 2.0 * FMediaFrameRateMonitor::RefreshSeconds, true);
	TestNearlyEqual(TEXT("The rate is right again within two refreshes of playback resuming"), Monitor.GetFrameRate(), 30.0f, 0.01f);

	// A pause restarts the window a zero rate needs before it means nothing was delivered.
	Monitor.RenewFrame();
	Play(Monitor, UntilNextRefreshSeconds, true);
	TestFalse(TEXT("Right after a pause, a whole window has not been measured"), Monitor.HasMeasuredWindow());
	Play(Monitor, FMediaFrameRateMonitor::WindowSeconds, true);
	TestTrue(TEXT("A whole window after the pause has been measured"), Monitor.HasMeasuredWindow());

	Monitor.Reset();
	TestFalse(TEXT("Reset forgets the measured window"), Monitor.HasMeasuredWindow());
	TestEqual(TEXT("Reset clears the frame rate"), Monitor.GetFrameRate(), 0.0f);
	TestEqual(TEXT("Reset clears the dropped total"), Monitor.GetTotalDroppedFrames(), uint64(0));
	TestEqual(TEXT("Reset clears the starved total"), Monitor.GetTotalStarvedFrames(), uint64(0));
	Monitor.CountStarvedFrame();
	TestEqual(TEXT("After a reset, counting waits for a delivery again"), Monitor.GetTotalStarvedFrames(), uint64(0));

	// A cumulative count is counted from the value given to Reset, and only by what it gains.
	Monitor.Reset(10);
	Monitor.CountFrame();
	Monitor.CountCumulativeDroppedFrames(12);
	Monitor.Update(0.0);
	TestEqual(TEXT("Only the increase since Reset is counted"), Monitor.GetTotalDroppedFrames(), uint64(2));
	Monitor.CountCumulativeDroppedFrames(15, false);
	Monitor.Update(0.0);
	TestEqual(TEXT("An increase that is not to be counted is skipped"), Monitor.GetTotalDroppedFrames(), uint64(2));
	Monitor.CountCumulativeDroppedFrames(16);
	Monitor.Update(0.0);
	TestEqual(TEXT("Counting resumes from the skipped value"), Monitor.GetTotalDroppedFrames(), uint64(3));
	Monitor.CountCumulativeDroppedFrames(0);
	Monitor.Update(0.0);
	TestEqual(TEXT("A count that went down, ex: a replaced sample queue, adds nothing"), Monitor.GetTotalDroppedFrames(), uint64(3));
	Monitor.CountCumulativeDroppedFrames(2);
	Monitor.Update(0.0);
	TestEqual(TEXT("Counting resumes from the replaced count"), Monitor.GetTotalDroppedFrames(), uint64(5));

	// The loading screen's thread can tick the media clock: what the count gained then is not measured. Without threads,
	// the other thread would be the game thread.
	if (FPlatformProcess::SupportsMultithreading())
	{
		Async(EAsyncExecution::Thread, [&Monitor]() { Monitor.CountCumulativeDroppedFrames(22); }).Wait();
		Monitor.CountCumulativeDroppedFrames(22);
		Monitor.Update(0.0);
		TestEqual(TEXT("What the count gained while ticked off the game thread is not counted"), Monitor.GetTotalDroppedFrames(), uint64(5));
		Monitor.CountCumulativeDroppedFrames(23);
		Monitor.Update(0.0);
		TestEqual(TEXT("Counting resumes on the game thread"), Monitor.GetTotalDroppedFrames(), uint64(6));

		// A Reset from another thread, ex: a flush processed on the loading screen's thread, applies on the game thread.
		Async(EAsyncExecution::Thread, [&Monitor]() { Monitor.Reset(30); }).Wait();
		TestEqual(TEXT("A Reset from another thread waits for the game thread"), Monitor.GetTotalDroppedFrames(), uint64(6));
		Monitor.Update(0.0);
		TestEqual(TEXT("A Reset from another thread applies at the next game thread call"), Monitor.GetTotalDroppedFrames(), uint64(0));
		Monitor.CountFrame();
		Monitor.CountCumulativeDroppedFrames(30);
		Monitor.Update(0.0);
		TestEqual(TEXT("The cumulative count after such a Reset is the new reference"), Monitor.GetTotalDroppedFrames(), uint64(0));
	}
	// A player whose samples are placeholders counts the frames it shows: the first count is the reference, then each new
	// frame is a delivery, and a count that stops growing is a stall.
	Monitor.Reset();
	for (int32 Frame = 0; Frame <= 60; ++Frame)
	{
		FakeSeconds += VideoFrameSeconds;
		Monitor.CountCumulativeShownFrames(100 + Frame, VideoFrameSeconds);
		Monitor.Update(VideoFrameSeconds);
	}
	TestNearlyEqual(TEXT("Shown frames count as delivered frames"), Monitor.GetFrameRate(), 30.0f, 0.01f);
	for (int32 Frame = 0; Frame <= 60; ++Frame)
	{
		FakeSeconds += VideoFrameSeconds;
		Monitor.CountCumulativeShownFrames(160, VideoFrameSeconds);
		Monitor.Update(VideoFrameSeconds);
	}
	TestEqual(TEXT("A shown count that stops growing reads zero after a whole window"), Monitor.GetFrameRate(), 0.0f);

	// Frames counted in batches, ex: the render thread caught up between two calls, are spread over the time since the
	// last call, so the rate still measures their pace.
	uint32 NumShown = 200;
	Monitor.Reset();
	Monitor.CountCumulativeShownFrames(NumShown, VideoFrameSeconds);
	for (int32 Pair = 0; Pair < 30; ++Pair)
	{
		FakeSeconds += 2.0 * VideoFrameSeconds;
		NumShown += 2;
		Monitor.CountCumulativeShownFrames(NumShown, VideoFrameSeconds);
		Monitor.Update(2.0 * VideoFrameSeconds);
	}
	TestNearlyEqual(TEXT("Frames counted two at a time read their pace"), Monitor.GetFrameRate(), 30.0f, 0.01f);
	FakeSeconds += 2.0;
	NumShown += 60;
	Monitor.CountCumulativeShownFrames(NumShown, VideoFrameSeconds);
	FakeSeconds += FMediaFrameRateMonitor::RefreshSeconds;
	Monitor.Update(VideoFrameSeconds);
	TestTrue(TEXT("A batch after a two second gap reads its pace over the gap, not the time it was counted in"), Monitor.GetFrameRate() > 0.0f && Monitor.GetFrameRate() < 31.0f);
	Monitor.Reset();

	// A frame expires once its duration, with the slack, passes at the current rate, unless it is renewed.
	constexpr double FrameSeconds = 0.1;
	constexpr double LongerThanFrameSeconds = 0.3;
	constexpr float NormalRate = 1.0f;
	Monitor.CountFrame();
	TestFalse(TEXT("A frame without a duration never expires"), Monitor.IsFrameExpired(NormalRate));
	Monitor.CountFrame(FrameSeconds);
	TestFalse(TEXT("A frame is current right after it is counted"), Monitor.IsFrameExpired(NormalRate));
	FakeSeconds += LongerThanFrameSeconds;
	TestFalse(TEXT("A frame counted this engine frame is not reported expired before the next update"), Monitor.IsFrameExpired(NormalRate));
	Monitor.Update(0.0);
	TestTrue(TEXT("A frame expires once its duration passes"), Monitor.IsFrameExpired(NormalRate));
	TestFalse(TEXT("A frame lasts longer at a slower rate"), Monitor.IsFrameExpired(0.25f));
	TestFalse(TEXT("A frame never expires at a zero rate"), Monitor.IsFrameExpired(0.0f));
	Monitor.RenewFrame();
	TestFalse(TEXT("A renewed frame is current again"), Monitor.IsFrameExpired(NormalRate));
	Monitor.CheckFrame();
	FakeSeconds += LongerThanFrameSeconds;
	TestFalse(TEXT("A checked frame is not reported expired before the next update, however long the engine frame takes"), Monitor.IsFrameExpired(NormalRate));
	Monitor.Update(0.0);
	TestFalse(TEXT("A frame stays current one engine frame past its duration"), Monitor.IsFrameExpired(NormalRate));
	FakeSeconds += LongerThanFrameSeconds;
	TestTrue(TEXT("After the update, a checked frame that outlived its duration and an engine frame is expired"), Monitor.IsFrameExpired(NormalRate));
	Monitor.Reset();
	TestFalse(TEXT("Reset forgets the frame"), Monitor.IsFrameExpired(NormalRate));

	// A 60 fps source on a 74 Hz engine: a frame that arrives just after an engine frame is shown for two engine frames,
	// longer than one and a half frames, without anything being late.
	constexpr double EngineFrame74Seconds = 1.0 / 74.0;
	constexpr double Frame60Seconds = 1.0 / 60.0;
	FakeSeconds += EngineFrame74Seconds;
	Monitor.Update(EngineFrame74Seconds);
	Monitor.CountFrame(Frame60Seconds);
	FakeSeconds += EngineFrame74Seconds;
	Monitor.Update(EngineFrame74Seconds);
	FakeSeconds += EngineFrame74Seconds;
	TestFalse(TEXT("A 60 fps frame shown for two 74 Hz engine frames is current"), Monitor.IsFrameExpired(NormalRate));
	Monitor.Update(EngineFrame74Seconds);
	FakeSeconds += EngineFrame74Seconds;
	TestTrue(TEXT("A 60 fps frame shown for three 74 Hz engine frames is expired"), Monitor.IsFrameExpired(NormalRate));
	Monitor.Reset();

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
