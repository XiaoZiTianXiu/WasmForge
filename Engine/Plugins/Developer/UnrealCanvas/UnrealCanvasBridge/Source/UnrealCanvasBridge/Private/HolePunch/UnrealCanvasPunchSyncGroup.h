// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// One clock for several punched videos: a sync group. The web names a group on
// each video surface of a compare grid (FUnrealCanvasHolePunchRect::Group), and each
// surface's media tier follows the group's clock instead of playing on its own,
// so takes of different lengths and frame rates stay frame for frame together.
// UUnrealCanvasHolePunchBinding holds one per group id and answers the web's group
// transport (MediaControl {"op":"group"}).
//
// Member i shows its clip at Time + Offset_i, clamped to the clip. The group is
// as long as its longest Duration - Offset and wraps to 0 there, every member
// with it. The clock moves only while every member is ready, and after a hold,
// a seek or a wrap it waits for every member to park on its frame first, so a
// slow decoder does not start late and stay late.
//
// A timeline's clips also name a window of group time (FReport::bHasWindow):
// the group is as long as the last window's end, and a member whose window is
// still well ahead or over does not hold the clock. The web can fix the length
// and have the clock stop there instead of wrapping (SetLength, SetLooping).
//
// The clock is advanced lazily from FPlatformTime, whenever a member or the web
// asks for it. Game thread.

#pragma once

#include "CoreMinimal.h"

class FUnrealCanvasPunchSyncGroup
{
public:
	/** Held: still, and members park on their frame of it. Starting: members were
	 *  asked to play from it, and it moves once they do, from where they are: a
	 *  player shows its first new frame some ticks after it is asked, and a clock
	 *  started at the ask would have every member behind it. Running: moving. */
	enum class EPhase : uint8
	{
		Held,
		Starting,
		Running,
	};

	/** What a member follows. */
	struct FClock
	{
		/** Group time in seconds, in [0, length) once the length is known. */
		double Time = 0.0;
		EPhase Phase = EPhase::Held;
		/** Bumped at every hold, seek, wrap and start, so a member's report says
		 *  which one it was measured against. */
		uint32 Seq = 0;
	};

	/** A member's state, reported by its media tier every tick. */
	struct FReport
	{
		/** The reporting tier's id: a rebuilt panel's old tier must not clear its
		 *  successor's report. */
		uint64 Client = 0;
		/** Open and showing its clip: not opening, reopening on a TMV or landing a
		 *  carried switch. */
		bool bReady = false;
		/** Will never be ready (no player takes the file): not waited for. */
		bool bFailed = false;
		double Duration = 0.0;
		double Offset = 0.0;
		/** The clock Seq the fields below were measured against. */
		uint32 Seq = 0;
		/** Held: parked on its frame of the clock. */
		bool bSettled = false;
		/** Starting: asked to play (its time is inside its clip), whether its
		 *  picture has moved since, and how far it is past its frame of the clock,
		 *  in seconds. */
		bool bAsked = false;
		bool bMoved = false;
		double Ahead = 0.0;
		/** FPlatformTime::Seconds() of the report. */
		double At = 0.0;
		/** The member's window of group time, in seconds (FUnrealCanvasHolePunchRect::bHasWindow).
		 *  Set, it holds the clock only from WindowLeadSeconds before its start until its end, and
		 *  counts its end towards the length instead of Duration - Offset. */
		bool bHasWindow = false;
		double WindowStart = 0.0;
		double WindowEnd = 0.0;
	};

	explicit FUnrealCanvasPunchSyncGroup(const FString& InId = FString()) : Id(InId) {}

	/** Members are keyed by their media slot (SUnrealCanvasHolePunchMedia). */
	void Report(int32 Member, const FReport& InReport);

	/** Forgets Member's report if Client wrote it. */
	void Forget(int32 Member, uint64 Client);

	/** A member the rect names with a window before its tier has reported (a clip the page has
	 *  just added) stands in as not ready with that window, so one added ahead of its window
	 *  does not hold the clock while its tier is built. Its tier's first report replaces it. */
	void ExpectMember(int32 Member, double WindowStart, double WindowEnd);

	/** Member's last report, null when there is none. */
	const FReport* FindReport(int32 Member) const { return Reports.Find(Member); }

	/** Runs the clock up to Now for the members the rect names now, and answers
	 *  what they follow. With no members (a payload that drops every surface for
	 *  a frame or two) it changes nothing and answers Peek. */
	FClock Advance(double Now, TConstArrayView<int32> Members);

	/** The clock as it stands at Now, changing nothing: for a state query. */
	FClock Peek(double Now) const;

	/** A group that does not loop and stopped at its end starts again from 0. */
	void Play(double Now);
	void Pause(double Now);

	/** Moves the clock and keeps the play state: members park on the new time,
	 *  then it runs on if it was. */
	void Seek(double Seconds, double Now);

	bool IsPlaying() const { return bPlaying; }

	/** Fixes the length in seconds, whatever the members say, until set again. 0 goes back to theirs.
	 *  A clock stopped past the new end moves to its last moment. */
	void SetLength(double Seconds, double Now);

	/** Whether the clock wraps to 0 at the length (the default) or stops there, paused, on its
	 *  last moment. */
	void SetLooping(bool bInLoop) { bLoop = bInLoop; }
	bool IsLooping() const { return bLoop; }

	/** The fixed length, else the longest window end or Duration - Offset over the members (a
	 *  member with no window counts once ready), 0 before any counts. */
	double GetLength() const { return Length; }

	/** Every member that holds the clock now and can be ready is, so the clock may run. */
	bool AreMembersReady() const { return bMembersReady; }

	EPhase GetPhase() const { return Phase; }

	/** When a rect last named the group. One no surface names for
	 *  UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds is dropped. */
	double LastNamedAt = 0.0;

	/** A park after a hold, a seek or a wrap is waited for this long at most, and
	 *  members starting to move this long, so one member that never lands does
	 *  not stop the others for good. */
	static constexpr double SettleTimeoutSeconds = 3.0;
	static constexpr double StartTimeoutSeconds = 1.0;

	/** A member the rect stops naming keeps its report this long, so one dropped
	 *  for a frame or two (a React remount) is ready again the moment it is back,
	 *  instead of holding the clock until it reports. */
	static constexpr double ReportKeepSeconds = 2.0;

	/** A member with a window holds the clock from this long before its window starts, so it is
	 *  open and parked on its first frame when its time comes. */
	static constexpr double WindowLeadSeconds = 0.25;

	/** Whether a member with that window is on at group time GroupTime; one without a window always is. */
	static bool IsInWindow(double GroupTime, bool bHasWindow, double WindowStart, double WindowEnd)
	{
		return !bHasWindow || (GroupTime >= WindowStart && GroupTime < WindowEnd);
	}

	/** A member's own time at group time GroupTime, from its window's start: what its opacity and volume keys go by. */
	static double LocalSecondsAt(double GroupTime, bool bHasWindow, double WindowStart)
	{
		return GroupTime - (bHasWindow ? WindowStart : 0.0);
	}

	/** A member playing with a running clock but off it by a frame or more is
	 *  trimmed by playing slightly fast or slow, on a player that can: the rate
	 *  it should play at next, given the rate it plays at and how far behind the
	 *  clock it is (seconds, negative ahead). Starts above TrimStartFrames, stops
	 *  below TrimStopFrames or when it has crossed over. */
	static float NextTrimRate(float Rate, double Behind, double FrameSeconds);
	static constexpr float TrimRateStep = 0.05f;
	static constexpr double TrimStartFrames = 1.0;
	static constexpr double TrimStopFrames = 0.5;

private:
	double TimeAt(double Now) const;

	/** TimeAt, wrapped as Advance would wrap it: 0 once a running clock has
	 *  reached the length, or its last moment when it does not loop. */
	double WrappedTimeAt(double Now) const;

	/** The latest time inside the length, where a seek past it lands and a group that does not
	 *  loop stops. */
	double LastTime() const;

	/** Whether a member holds the clock at group time AtTime (WindowLeadSeconds). */
	static bool MattersAt(const FReport& R, double AtTime);

	/** Stops the clock at AtTime. Members park there before it runs again. */
	void Hold(double AtTime, double Now, const TCHAR* Why);

	/** Length and readiness from the members' reports. Drops the reports of
	 *  slots that have not been members for ReportKeepSeconds. */
	void UpdateMembers(double Now, TConstArrayView<int32> Members);

	FString Id;
	/** Held and Starting: the time. Running: the time at AnchorAt. */
	double Time = 0.0;
	double AnchorAt = 0.0;
	EPhase Phase = EPhase::Held;
	uint32 Seq = 1;
	/** When the phase began, for the start timeout. */
	double PhaseSince = 0.0;
	/** Held: since when only the members' park has been waited for, negative
	 *  while something else is (a member opening, no play asked for). */
	double SettleSince = -1.0;
	bool bPlaying = false;
	double Length = 0.0;
	/** SetLength's, 0 when the members decide. */
	double FixedLength = 0.0;
	/** The members' own length, as Advance last found it. */
	double MembersLength = 0.0;
	bool bLoop = true;
	bool bMembersReady = false;
	TMap<int32, FReport> Reports;
};

/**
 * A value that changes over a timeline clip's time, as its opacity or volume does: a constant,
 * or keys by clip-local seconds, straight lines between them and held before the first and
 * after the last.
 */
struct FUnrealCanvasPunchKeyedValue
{
	struct FKey
	{
		double Seconds = 0.0;
		double Value = 0.0;
	};

	/** The value with no keys. */
	double Constant = 1.0;

	/** By time. Keys at the same time step from the first to the last. */
	TArray<FKey> Keys;

	double Evaluate(double LocalSeconds) const;
};

/**
 * How early a member whose time is still to come (a negative offset) starts
 * playing, so its first frames are on time: about as long as its player takes
 * to show the first new frame. Learned from starts that really were lead-ins:
 * a measurement begins when the lead-in starts, under the clock's Seq then, and
 * any reading under another Seq (a pause, seek, wrap or hold since) abandons it,
 * as Cancel does for anything the member does to its player meanwhile.
 */
class FUnrealCanvasPunchLeadIn
{
public:
	/** How long before its time the member starts, in seconds. */
	double GetSeconds() const { return Seconds; }

	/** The member started early, under clock Seq. */
	void Begin(uint32 Seq);

	/** The start will not be measured: anything but a lead-in that ran into its time. */
	void Cancel();

	bool IsMeasuring() const { return bMeasuring; }

	/** A drift reading taken `SinceTime` seconds after the member's time came,
	 *  under clock Seq: how far it plays behind the clock (seconds, negative
	 *  ahead). Learns from the mean of the readings once the window is over, and
	 *  answers true when it did. */
	bool Sample(uint32 Seq, double SinceTime, double Behind);

	/** The last start's error, as learned from, in seconds (positive late). */
	double GetLastError() const { return LastError; }

	/** Where the lead starts (about an engine frame), its most, the share of each
	 *  start's error it learns (one start that fell between engine frames does not
	 *  throw it off), and the reading window: after the first frames, before the
	 *  member's drift is trimmed (SUnrealCanvasHolePunchMedia's TrimSettleSeconds). */
	static constexpr double InitialSeconds = 0.03;
	static constexpr double MaxSeconds = 0.3;
	static constexpr double LearnRate = 0.5;
	static constexpr double SampleFromSeconds = 0.15;
	static constexpr double SampleUntilSeconds = 0.5;

private:
	double Seconds = InitialSeconds;
	bool bMeasuring = false;
	uint32 MeasureSeq = 0;
	double Sum = 0.0;
	int32 Count = 0;
	double LastError = 0.0;
};
