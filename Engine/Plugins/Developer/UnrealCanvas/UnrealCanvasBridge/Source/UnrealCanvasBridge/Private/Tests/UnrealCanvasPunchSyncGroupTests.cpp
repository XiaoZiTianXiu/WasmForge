// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/UnrealCanvasPunchSyncGroup.h"

namespace UE::UnrealCanvasBridge::Tests::SyncGroup
{
	using FGroup = FUnrealCanvasPunchSyncGroup;
	using EPhase = FUnrealCanvasPunchSyncGroup::EPhase;

	/** Extra surfaces with these keys, in this order ("" for none). */
	TArray<FUnrealCanvasHolePunchRect> SurfacesKeyed(const TArray<FString>& Keys)
	{
		TArray<FUnrealCanvasHolePunchRect> Out;
		for (const FString& Key : Keys)
		{
			Out.AddDefaulted_GetRef().Key = Key;
		}
		return Out;
	}

	/** Each surface's slot, in list order. */
	TArray<int32> SlotsInOrder(const TArray<FUnrealCanvasHolePunchRect>& Surfaces)
	{
		TArray<int32> Out;
		for (const FUnrealCanvasHolePunchRect& Surface : Surfaces)
		{
			Out.Add(Surface.SurfaceSlot);
		}
		return Out;
	}

	FGroup::FReport Ready(double Duration, double Offset = 0.0)
	{
		FGroup::FReport R;
		R.Client = 1;
		R.bReady = true;
		R.Duration = Duration;
		R.Offset = Offset;
		return R;
	}

	/** A timeline's clip: R on from Start to End of group time. */
	FGroup::FReport InWindow(FGroup::FReport R, double Start, double End)
	{
		R.bHasWindow = true;
		R.WindowStart = Start;
		R.WindowEnd = End;
		return R;
	}

	/** Every member reports parked on the clock it was given. */
	void ParkAll(FGroup& Group, const TArray<FGroup::FReport>& Base, const FGroup::FClock& Clock, double Now)
	{
		for (int32 Member = 0; Member < Base.Num(); ++Member)
		{
			FGroup::FReport R = Base[Member];
			R.Seq = Clock.Seq;
			R.bSettled = true;
			R.At = Now;
			Group.Report(Member, R);
		}
	}

	/** Every member reports it was asked to play and has moved `Ahead` past its frame. */
	void MoveAll(FGroup& Group, const TArray<FGroup::FReport>& Base, const FGroup::FClock& Clock, double Now, double Ahead)
	{
		for (int32 Member = 0; Member < Base.Num(); ++Member)
		{
			FGroup::FReport R = Base[Member];
			R.Seq = Clock.Seq;
			R.bAsked = true;
			R.bMoved = true;
			R.Ahead = Ahead;
			R.At = Now;
			Group.Report(Member, R);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSyncGroupClock,
	"UnrealCanvas.HolePunch.SyncGroup.Clock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSyncGroupClock::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::SyncGroup;
	const TArray<int32> Members = {0, 1, 2};
	const TArray<FGroup::FReport> Base = {Ready(20.0), Ready(12.0), Ready(31.0, 1.0)};

	FGroup Group(TEXT("test"));
	double Now = 100.0;

	// The barrier: play asked for, but one member is still opening.
	Group.Play(Now);
	Group.Report(0, Base[0]);
	Group.Report(2, Base[2]);
	FGroup::FClock Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("playing is the request"), Group.IsPlaying());
	TestFalse(TEXT("not ready while a member opens"), Group.AreMembersReady());
	TestTrue(TEXT("held while a member opens"), Clock.Phase == EPhase::Held);
	TestEqual(TEXT("length over the ready members"), Group.GetLength(), 30.0);

	// All open, none parked yet: still held.
	Group.Report(1, Base[1]);
	Clock = Group.Advance(Now += 0.1, Members);
	TestTrue(TEXT("ready once all are open"), Group.AreMembersReady());
	TestTrue(TEXT("held until parked"), Clock.Phase == EPhase::Held);

	// All parked: starting, frozen until they move.
	ParkAll(Group, Base, Clock, Now);
	Clock = Group.Advance(Now += 0.05, Members);
	TestTrue(TEXT("starting once parked"), Clock.Phase == EPhase::Starting);
	Clock = Group.Advance(Now += 0.05, Members);
	TestEqual(TEXT("frozen while starting"), Clock.Time, 0.0);

	// They moved 40 ms past their frames: the clock takes up from there.
	MoveAll(Group, Base, Clock, Now, 0.04);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("running once they move"), Clock.Phase == EPhase::Running);
	TestTrue(TEXT("takes up where they are"), FMath::IsNearlyEqual(Clock.Time, 0.04, 1e-9));
	Clock = Group.Advance(Now += 2.0, Members);
	TestTrue(TEXT("runs with wall time"), FMath::IsNearlyEqual(Clock.Time, 2.04, 1e-9));

	// Pause stops it where it is; a seek moves it and keeps the play state.
	Group.Pause(Now);
	Clock = Group.Advance(Now += 1.0, Members);
	TestTrue(TEXT("paused is held"), Clock.Phase == EPhase::Held);
	TestTrue(TEXT("paused where it was"), FMath::IsNearlyEqual(Clock.Time, 2.04, 1e-9));
	Group.Seek(7.5, Now);
	Clock = Group.Advance(Now, Members);
	TestEqual(TEXT("seek moves the clock"), Clock.Time, 7.5);
	TestFalse(TEXT("a seek keeps pause"), Group.IsPlaying());
	Group.Seek(99.0, Now);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("a seek stays inside the length"), Clock.Time < Group.GetLength() && Clock.Time > 29.9);

	// Playing from 29.5 s: wraps at the length, held at 0 until all park again.
	Group.Seek(29.5, Now);
	Group.Play(Now);
	Clock = Group.Advance(Now, Members);
	ParkAll(Group, Base, Clock, Now);
	Clock = Group.Advance(Now, Members);
	MoveAll(Group, Base, Clock, Now, 0.0);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("running before the wrap"), Clock.Phase == EPhase::Running);
	const uint32 SeqBefore = Clock.Seq;
	Clock = Group.Advance(Now += 0.6, Members);
	TestEqual(TEXT("wraps to 0"), Clock.Time, 0.0);
	TestTrue(TEXT("held at the wrap"), Clock.Phase == EPhase::Held);
	TestTrue(TEXT("a wrap is a new park"), Clock.Seq != SeqBefore);
	TestTrue(TEXT("still playing after the wrap"), Group.IsPlaying());

	// A member that will never be ready is not waited for; one reopening holds the clock.
	ParkAll(Group, Base, Clock, Now);
	Clock = Group.Advance(Now, Members);
	MoveAll(Group, Base, Clock, Now, 0.0);
	Clock = Group.Advance(Now, Members);
	FGroup::FReport Reopening = Base[1];
	Reopening.bReady = false;
	Group.Report(1, Reopening);
	Clock = Group.Advance(Now += 0.5, Members);
	TestTrue(TEXT("a reopening member holds the clock"), Clock.Phase == EPhase::Held);
	FGroup::FReport Failed = Base[1];
	Failed.bReady = false;
	Failed.bFailed = true;
	Group.Report(1, Failed);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("a failed member is not waited for"), Group.AreMembersReady());

	// A start where nobody moves gives up after the timeout and runs anyway.
	ParkAll(Group, {Base[0]}, Clock, Now);
	FGroup::FReport Parked2 = Base[2];
	Parked2.Seq = Clock.Seq;
	Parked2.bSettled = true;
	Group.Report(2, Parked2);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("starting with the failed member left out"), Clock.Phase == EPhase::Starting);
	Clock = Group.Advance(Now += FGroup::StartTimeoutSeconds + 0.1, Members);
	TestTrue(TEXT("runs after the start timeout"), Clock.Phase == EPhase::Running);

	// A member that leaves the rect no longer counts.
	Clock = Group.Advance(Now, TArray<int32>{0});
	TestEqual(TEXT("length over the members named now"), Group.GetLength(), 20.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSyncGroupRemountGap,
	"UnrealCanvas.HolePunch.SyncGroup.RemountGap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSyncGroupRemountGap::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::SyncGroup;
	const TArray<int32> Members = {0, 1, 2};
	const TArray<FGroup::FReport> Base = {Ready(20.0), Ready(12.0), Ready(31.0)};

	// A running clock.
	FGroup Group(TEXT("gap"));
	double Now = 100.0;
	Group.Play(Now);
	ParkAll(Group, Base, Group.Advance(Now, Members), Now);
	FGroup::FClock Clock = Group.Advance(Now, Members);
	MoveAll(Group, Base, Clock, Now, 0.0);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("running"), Clock.Phase == EPhase::Running);
	const uint32 Seq = Clock.Seq;

	// Every surface dropped for a few frames, polled meanwhile: nothing changes.
	for (int32 Tick = 0; Tick < 5; ++Tick)
	{
		Now += 0.04;
		const FGroup::FClock Peeked = Group.Peek(Now);
		const FGroup::FClock Gap = Group.Advance(Now, TArray<int32>());
		TestTrue(TEXT("a poll in the gap leaves it running"), Peeked.Phase == EPhase::Running && Gap.Phase == EPhase::Running);
		TestEqual(TEXT("a poll in the gap keeps its Seq"), Gap.Seq, Seq);
		TestTrue(TEXT("the clock goes on in the gap"), FMath::IsNearlyEqual(Gap.Time, Now - 100.0, 1e-9));
	}
	TestTrue(TEXT("the gap keeps readiness"), Group.AreMembersReady());
	TestEqual(TEXT("the gap keeps the length"), Group.GetLength(), 31.0);

	// Back: no hold, no re-park.
	Clock = Group.Advance(Now += 0.04, Members);
	TestTrue(TEXT("still running when the surfaces are back"), Clock.Phase == EPhase::Running);
	TestEqual(TEXT("same Seq when the surfaces are back"), Clock.Seq, Seq);

	// One surface dropped while the others tick: its last report stands for the gap.
	for (int32 Tick = 0; Tick < 5; ++Tick)
	{
		Now += 0.04;
		for (int32 Member = 0; Member < 2; ++Member)
		{
			FGroup::FReport R = Base[Member];
			R.Seq = Seq;
			R.At = Now;
			Group.Report(Member, R);
		}
		Clock = Group.Advance(Now, TArray<int32>{0, 1});
	}
	Clock = Group.Advance(Now += 0.04, Members);
	TestTrue(TEXT("a member back from a short drop does not hold the clock"), Clock.Phase == EPhase::Running && Clock.Seq == Seq);

	// Dropped for longer than ReportKeepSeconds, its report goes: back, it holds the
	// clock until its tier reports again.
	for (double T = 0.0; T < FGroup::ReportKeepSeconds + 0.5; T += 0.25)
	{
		Now += 0.25;
		for (int32 Member = 0; Member < 2; ++Member)
		{
			FGroup::FReport R = Base[Member];
			R.Seq = Seq;
			R.At = Now;
			Group.Report(Member, R);
		}
		Group.Advance(Now, TArray<int32>{0, 1});
	}
	Clock = Group.Advance(Now += 0.04, Members);
	TestTrue(TEXT("a member gone for long waits to report again"), Clock.Phase == EPhase::Held);

	// A pause with the wrap still to come stops at 0, where Advance would have wrapped.
	FGroup Wrapping(TEXT("wrap"));
	Now = 200.0;
	Wrapping.Play(Now);
	ParkAll(Wrapping, Base, Wrapping.Advance(Now, Members), Now);
	Clock = Wrapping.Advance(Now, Members);
	MoveAll(Wrapping, Base, Clock, Now, 0.0);
	Wrapping.Advance(Now, Members);
	Wrapping.Seek(30.9, Now);
	ParkAll(Wrapping, Base, Wrapping.Advance(Now, Members), Now);
	Clock = Wrapping.Advance(Now, Members);
	MoveAll(Wrapping, Base, Clock, Now, 0.0);
	Wrapping.Advance(Now, Members);
	TestTrue(TEXT("past the length before anyone ran it, a peek reads 0"), Wrapping.Peek(Now + 0.5).Time == 0.0);
	Wrapping.Pause(Now + 0.5);
	TestEqual(TEXT("a pause there stops at 0"), Wrapping.Peek(Now + 0.5).Time, 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSyncGroupTrimRate,
	"UnrealCanvas.HolePunch.SyncGroup.TrimRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSyncGroupTrimRate::RunTest(const FString& Parameters)
{
	using FGroup = FUnrealCanvasPunchSyncGroup;
	const double Frame = 1.0 / 30.0;
	const float Fast = 1.0f + FGroup::TrimRateStep;
	const float Slow = 1.0f - FGroup::TrimRateStep;
	TestEqual(TEXT("under a frame: left at 1x"), FGroup::NextTrimRate(1.0f, 0.9 * Frame, Frame), 1.0f);
	TestEqual(TEXT("behind by more than a frame: faster"), FGroup::NextTrimRate(1.0f, 1.2 * Frame, Frame), Fast);
	TestEqual(TEXT("ahead by more than a frame: slower"), FGroup::NextTrimRate(1.0f, -1.2 * Frame, Frame), Slow);
	TestEqual(TEXT("still behind: stays faster"), FGroup::NextTrimRate(Fast, 0.7 * Frame, Frame), Fast);
	TestEqual(TEXT("within half a frame: back to 1x"), FGroup::NextTrimRate(Fast, 0.4 * Frame, Frame), 1.0f);
	TestEqual(TEXT("crossed over: back to 1x"), FGroup::NextTrimRate(Fast, -0.7 * Frame, Frame), 1.0f);
	TestEqual(TEXT("crossed over the other way: back to 1x"), FGroup::NextTrimRate(Slow, 0.7 * Frame, Frame), 1.0f);
	TestEqual(TEXT("no frame rate: left at 1x"), FGroup::NextTrimRate(1.0f, 1.0, 0.0), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSyncGroupLeadIn,
	"UnrealCanvas.HolePunch.SyncGroup.LeadIn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSyncGroupLeadIn::RunTest(const FString& Parameters)
{
	using FLeadIn = FUnrealCanvasPunchLeadIn;
	auto RunReadings = [](FLeadIn& LeadIn, uint32 Seq, double Behind)
	{
		bool bLearned = false;
		for (double Since = 0.0; Since <= FLeadIn::SampleUntilSeconds + 0.1; Since += 1.0 / 30.0)
		{
			bLearned |= LeadIn.Sample(Seq, Since, Behind);
		}
		return bLearned;
	};

	// A lead-in that ran into its time, 20 ms late: learns half of it.
	FLeadIn LeadIn;
	TestEqual(TEXT("starts at the initial lead"), LeadIn.GetSeconds(), FLeadIn::InitialSeconds);
	LeadIn.Begin(5);
	TestTrue(TEXT("a measured lead-in learns"), RunReadings(LeadIn, 5, 0.02));
	TestTrue(TEXT("by half the error"), FMath::IsNearlyEqual(LeadIn.GetSeconds(), FLeadIn::InitialSeconds + FLeadIn::LearnRate * 0.02, 1e-9));
	TestFalse(TEXT("once per lead-in"), LeadIn.IsMeasuring());
	const double Learned = LeadIn.GetSeconds();

	// Paused, sought or wrapped mid lead-in: the readings of the next start, under
	// another Seq, are not this lead-in's.
	LeadIn.Begin(7);
	TestFalse(TEXT("readings after a hold do not learn"), RunReadings(LeadIn, 9, 0.2));
	TestEqual(TEXT("the lead is unchanged by them"), LeadIn.GetSeconds(), Learned);
	TestFalse(TEXT("and the measurement is gone"), LeadIn.IsMeasuring());
	TestFalse(TEXT("nor do later readings under the old Seq"), RunReadings(LeadIn, 7, 0.2));
	TestEqual(TEXT("still unchanged"), LeadIn.GetSeconds(), Learned);

	// Cancelled by the member (a seek, a pause, a reopen): nothing learned.
	LeadIn.Begin(11);
	LeadIn.Sample(11, 0.2, 0.1);
	LeadIn.Cancel();
	TestFalse(TEXT("a cancelled lead-in does not learn"), RunReadings(LeadIn, 11, 0.1));
	TestEqual(TEXT("unchanged after a cancel"), LeadIn.GetSeconds(), Learned);

	// An ordinary start, never begun as a lead-in: nothing learned.
	TestFalse(TEXT("an ordinary start does not learn"), RunReadings(LeadIn, 12, 0.1));
	TestEqual(TEXT("unchanged by an ordinary start"), LeadIn.GetSeconds(), Learned);

	// Readings only from the first frames on, and the lead stays within bounds.
	FLeadIn Early;
	Early.Begin(1);
	Early.Sample(1, 0.05, 1.0);
	TestTrue(TEXT("readings before SampleFromSeconds are left out"), Early.Sample(1, FLeadIn::SampleUntilSeconds, 0.0));
	TestEqual(TEXT("so they do not count"), Early.GetSeconds(), FLeadIn::InitialSeconds);
	FLeadIn Late;
	for (int32 Start = 0; Start < 20; ++Start)
	{
		Late.Begin(Start);
		RunReadings(Late, Start, 1.0);
	}
	TestEqual(TEXT("at most MaxSeconds"), Late.GetSeconds(), FLeadIn::MaxSeconds);
	FLeadIn TooEarly;
	TooEarly.Begin(1);
	RunReadings(TooEarly, 1, -1.0);
	TestEqual(TEXT("never below 0"), TooEarly.GetSeconds(), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSyncGroupWindows,
	"UnrealCanvas.HolePunch.SyncGroup.Windows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSyncGroupWindows::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::SyncGroup;
	const TArray<int32> Members = {0, 1, 2};
	// A timeline: clip 0 on from 0 to 3 s, clip 1 from 4 to 8 s, still opening, and
	// clip 2 from 6 to 9 s, just added, so its tier has not reported yet.
	const FGroup::FReport Clip0 = InWindow(Ready(10.0), 0.0, 3.0);
	const FGroup::FReport Clip1 = InWindow(Ready(10.0, -4.0), 4.0, 8.0);
	FGroup::FReport Opening1 = Clip1;
	Opening1.bReady = false;

	FGroup Group(TEXT("timeline"));
	double Now = 100.0;
	Group.Play(Now);
	Group.Report(0, Clip0);
	Group.Report(1, Opening1);
	Group.ExpectMember(2, 6.0, 9.0);
	FGroup::FClock Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("clips whose windows are still ahead do not hold the clock"), Group.AreMembersReady());
	TestEqual(TEXT("as long as the last window, its clip open or not"), Group.GetLength(), 9.0);
	const FGroup::FReport* Expected = Group.FindReport(2);
	TestTrue(TEXT("a clip with no tier yet stands in with its window, not ready"),
		Expected && Expected->bHasWindow && Expected->WindowEnd == 9.0 && !Expected->bReady);

	// Only the clip that is on parks and starts.
	ParkAll(Group, {Clip0}, Clock, Now);
	Clock = Group.Advance(Now += 0.05, Members);
	TestTrue(TEXT("starting once the clip that is on parks"), Clock.Phase == EPhase::Starting);
	MoveAll(Group, {Clip0}, Clock, Now, 0.0);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("running once it moves"), Clock.Phase == EPhase::Running);
	const double StartedAt = Now;

	// Between two windows nothing is on: clip 0 reopening there holds nothing.
	FGroup::FReport Reopening0 = Clip0;
	Reopening0.bReady = false;
	Group.Report(0, Reopening0);
	Clock = Group.Advance(Now = StartedAt + 3.5, Members);
	TestTrue(TEXT("a gap between windows runs on"), Clock.Phase == EPhase::Running);
	Group.Report(0, Clip0);

	// Clip 1 still opening just before its window: the clock waits for it there.
	Clock = Group.Advance(Now = StartedAt + 4.0 - FGroup::WindowLeadSeconds + 0.05, Members);
	TestTrue(TEXT("a clip about to come on holds the clock until it is open"), Clock.Phase == EPhase::Held);
	TestFalse(TEXT("not ready while it opens"), Group.AreMembersReady());

	// Open and parked, it starts the clock again. Clip 0 is over and clip 2 not on yet.
	Group.Report(1, Clip1);
	Clock = Group.Advance(Now += 0.1, Members);
	TestTrue(TEXT("ready once it is open"), Group.AreMembersReady());
	ParkAll(Group, {Clip0, Clip1}, Clock, Now);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("starting once the clip coming on parks"), Clock.Phase == EPhase::Starting);

	// Clip 2 on, with no tier yet: its stand-in holds the clock until its tier reports.
	Group.Seek(7.0, Now);
	Clock = Group.Advance(Now, Members);
	TestFalse(TEXT("a clip on now with no tier yet holds the clock"), Group.AreMembersReady());
	Group.Report(2, InWindow(Ready(5.0, -6.0), 6.0, 9.0));
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("ready once its tier reports"), Group.AreMembersReady());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSyncGroupLengthAndLoop,
	"UnrealCanvas.HolePunch.SyncGroup.LengthAndLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSyncGroupLengthAndLoop::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::SyncGroup;
	const TArray<int32> Members = {0};
	const TArray<FGroup::FReport> Base = {Ready(10.0)};

	// A fixed length that does not loop, running.
	FGroup Group(TEXT("once"));
	double Now = 100.0;
	TestTrue(TEXT("loops by default"), Group.IsLooping());
	Group.SetLooping(false);
	Group.SetLength(4.0, Now);
	Group.Play(Now);
	ParkAll(Group, Base, Group.Advance(Now, Members), Now);
	FGroup::FClock Clock = Group.Advance(Now, Members);
	MoveAll(Group, Base, Clock, Now, 0.0);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("running"), Clock.Phase == EPhase::Running);
	TestEqual(TEXT("a fixed length wins over the members'"), Group.GetLength(), 4.0);

	// Past the length it stops on its last moment, paused, instead of wrapping.
	const double PeekedEnd = Group.Peek(Now + 4.5).Time;
	TestTrue(TEXT("a peek past the end reads the last moment"), PeekedEnd > 3.99 && PeekedEnd < 4.0);
	Clock = Group.Advance(Now += 4.5, Members);
	TestTrue(TEXT("held at the end"), Clock.Phase == EPhase::Held);
	TestFalse(TEXT("paused at the end"), Group.IsPlaying());
	TestTrue(TEXT("on its last moment, inside the length"), Clock.Time > 3.99 && Clock.Time < 4.0);
	Clock = Group.Advance(Now += 1.0, Members);
	TestTrue(TEXT("stays there"), Clock.Phase == EPhase::Held && Clock.Time > 3.99);

	// A play from there starts again from 0; a seek past the end lands on the last moment.
	Group.Play(Now);
	Clock = Group.Advance(Now, Members);
	TestEqual(TEXT("a play from the end starts from 0"), Clock.Time, 0.0);
	TestTrue(TEXT("playing again"), Group.IsPlaying());
	Group.Seek(50.0, Now);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("a seek stays inside the fixed length"), Clock.Time > 3.99 && Clock.Time < 4.0);
	TestTrue(TEXT("a seek keeps playing"), Group.IsPlaying());

	// Paused past a shorter length, the clock moves back inside it.
	Group.Pause(Now);
	Group.Seek(3.5, Now);
	Group.SetLength(2.0, Now);
	Clock = Group.Advance(Now, Members);
	TestTrue(TEXT("a shorter length moves a paused clock to its last moment"), Clock.Time > 1.99 && Clock.Time < 2.0);
	Group.Play(Now);

	// Cleared, the members' length comes back at once: a seek in the same command is not held to the
	// old fixed length. Looping again, the end wraps.
	Group.SetLength(0.0, Now);
	TestEqual(TEXT("cleared, the members' length at once"), Group.GetLength(), 10.0);
	Group.Seek(6.0, Now);
	TestEqual(TEXT("a seek with the clear lands past the old length"), Group.Peek(Now).Time, 6.0);
	Group.SetLooping(true);
	Clock = Group.Advance(Now, Members);
	TestEqual(TEXT("cleared, the members' length"), Group.GetLength(), 10.0);
	Group.Seek(9.5, Now);
	ParkAll(Group, Base, Group.Advance(Now, Members), Now);
	Clock = Group.Advance(Now, Members);
	MoveAll(Group, Base, Clock, Now, 0.0);
	Clock = Group.Advance(Now, Members);
	Clock = Group.Advance(Now += 0.6, Members);
	TestEqual(TEXT("looping, the end wraps to 0"), Clock.Time, 0.0);
	TestTrue(TEXT("and plays on"), Group.IsPlaying());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchKeyedValueEvaluate,
	"UnrealCanvas.HolePunch.SyncGroup.KeyedValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchKeyedValueEvaluate::RunTest(const FString& Parameters)
{
	FUnrealCanvasPunchKeyedValue Value;
	TestEqual(TEXT("no keys: 1 by default"), Value.Evaluate(3.0), 1.0);
	Value.Constant = 0.25;
	TestEqual(TEXT("no keys: the number"), Value.Evaluate(-2.0), 0.25);

	Value.Keys = {{1.0, 0.0}, {3.0, 1.0}, {3.0, 0.5}, {5.0, 0.5}};
	TestEqual(TEXT("before the first key: its value"), Value.Evaluate(0.0), 0.0);
	TestEqual(TEXT("on the first key"), Value.Evaluate(1.0), 0.0);
	TestTrue(TEXT("a straight line between keys"), FMath::IsNearlyEqual(Value.Evaluate(2.5), 0.75, 1e-9));
	TestEqual(TEXT("keys at one time step to the last of them"), Value.Evaluate(3.0), 0.5);
	TestEqual(TEXT("after the last key: its value"), Value.Evaluate(9.0), 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSurfaceSlotsAssign,
	"UnrealCanvas.HolePunch.SurfaceSlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSurfaceSlotsAssign::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::SyncGroup;
	double Now = 100.0;

	// Without keys a surface goes by its place: 2 + its place, as before.
	FUnrealCanvasPunchSurfaceSlots Grid;
	TArray<FUnrealCanvasHolePunchRect> Tiles = SurfacesKeyed({TEXT(""), TEXT(""), TEXT("")});
	Grid.Assign(Tiles, Now);
	TestTrue(TEXT("without keys, 2 + the place in the list"), SlotsInOrder(Tiles) == TArray<int32>({2, 3, 4}));
	Tiles = SurfacesKeyed({TEXT(""), TEXT("")});
	Grid.Assign(Tiles, Now += 0.1);
	Tiles = SurfacesKeyed({TEXT(""), TEXT(""), TEXT("")});
	Grid.Assign(Tiles, Now += 0.1);
	TestEqual(TEXT("a place dropped for a moment comes back to its slot"), Tiles[2].SurfaceSlot, 4);

	// A timeline's clips keep their slots when a clip goes in below them, one is
	// dropped, and they change places.
	FUnrealCanvasPunchSurfaceSlots Timeline;
	TArray<FUnrealCanvasHolePunchRect> Clips = SurfacesKeyed({TEXT("a"), TEXT("b"), TEXT("c")});
	Timeline.Assign(Clips, Now);
	Clips = SurfacesKeyed({TEXT("d"), TEXT("b"), TEXT("c")});
	Timeline.Assign(Clips, Now += 0.1);
	TestTrue(TEXT("kept by key with a clip inserted below and another dropped"), Clips[1].SurfaceSlot == 3 && Clips[2].SurfaceSlot == 4);
	TestEqual(TEXT("a new key takes a free slot, not the dropped clip's"), Clips[0].SurfaceSlot, 5);
	Clips = SurfacesKeyed({TEXT("c"), TEXT("d"), TEXT("b")});
	Timeline.Assign(Clips, Now += 0.1);
	TestTrue(TEXT("kept by key when reordered"), SlotsInOrder(Clips) == TArray<int32>({4, 5, 3}));

	// Once its tiers have closed, the dropped clip's slot goes to the next new key.
	Clips = SurfacesKeyed({TEXT("c"), TEXT("d"), TEXT("b"), TEXT("e")});
	Timeline.Assign(Clips, Now += FUnrealCanvasPunchSurfaceSlots::KeepSeconds + 0.1);
	TestEqual(TEXT("a slot free again goes to a new key"), Clips[3].SurfaceSlot, 2);

	// A key named twice: the second goes by its place, in a slot of its own.
	Clips = SurfacesKeyed({TEXT("c"), TEXT("c")});
	Timeline.Assign(Clips, Now += 0.1);
	TestTrue(TEXT("a key named twice still gets two slots"), Clips[0].SurfaceSlot == 4 && Clips[1].SurfaceSlot != 4);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
