// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchSyncGroup.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchSync, Log, All);

namespace UnrealCanvasPunchSyncDefs
{
	/** A seek to the group's length or past it lands this far short of it, so the
	 *  time stays in [0, length). */
	constexpr double EndSeconds = 0.001;
}

void FUnrealCanvasPunchSyncGroup::Report(int32 Member, const FReport& InReport)
{
	Reports.Add(Member, InReport);
}

void FUnrealCanvasPunchSyncGroup::Forget(int32 Member, uint64 Client)
{
	const FReport* Existing = Reports.Find(Member);
	if (Existing && Existing->Client == Client)
	{
		Reports.Remove(Member);
	}
}

void FUnrealCanvasPunchSyncGroup::ExpectMember(int32 Member, double WindowStart, double WindowEnd)
{
	if (!Reports.Contains(Member))
	{
		FReport Expected;
		Expected.bHasWindow = true;
		Expected.WindowStart = WindowStart;
		Expected.WindowEnd = WindowEnd;
		Reports.Add(Member, Expected);
	}
}

double FUnrealCanvasPunchSyncGroup::TimeAt(double Now) const
{
	return Phase == EPhase::Running ? Time + (Now - AnchorAt) : Time;
}

double FUnrealCanvasPunchSyncGroup::WrappedTimeAt(double Now) const
{
	const double At = TimeAt(Now);
	if (Phase != EPhase::Running || Length <= 0.0 || At < Length)
	{
		return At;
	}
	return bLoop ? 0.0 : LastTime();
}

double FUnrealCanvasPunchSyncGroup::LastTime() const
{
	return FMath::Max(0.0, Length - UnrealCanvasPunchSyncDefs::EndSeconds);
}

bool FUnrealCanvasPunchSyncGroup::MattersAt(const FReport& R, double AtTime)
{
	return !R.bHasWindow || (R.WindowStart - AtTime <= WindowLeadSeconds && AtTime < R.WindowEnd);
}

FUnrealCanvasPunchSyncGroup::FClock FUnrealCanvasPunchSyncGroup::Peek(double Now) const
{
	FClock Out;
	Out.Time = WrappedTimeAt(Now);
	Out.Phase = Phase;
	Out.Seq = Seq;
	return Out;
}

float FUnrealCanvasPunchSyncGroup::NextTrimRate(float Rate, double Behind, double FrameSeconds)
{
	const double Frames = FrameSeconds > 0.0 ? FMath::Abs(Behind) / FrameSeconds : 0.0;
	if (Rate == 1.0f)
	{
		return Frames > TrimStartFrames ? (Behind > 0.0 ? 1.0f + TrimRateStep : 1.0f - TrimRateStep) : 1.0f;
	}
	const bool bCrossed = (Behind > 0.0) != (Rate > 1.0f);
	return Frames < TrimStopFrames || bCrossed ? 1.0f : Rate;
}

void FUnrealCanvasPunchSyncGroup::Hold(double AtTime, double Now, const TCHAR* Why)
{
	Time = FMath::Max(0.0, AtTime);
	Phase = EPhase::Held;
	++Seq;
	PhaseSince = Now;
	SettleSince = -1.0;
	UE_LOGF(LogUnrealCanvasPunchSync, Log, "sync group '%ls' held at %.3fs (%ls)", *Id, Time, Why);
}

void FUnrealCanvasPunchSyncGroup::UpdateMembers(double Now, TConstArrayView<int32> Members)
{
	// A member's tier reports every tick, so a report this old is from a slot
	// the rect stopped naming a while ago.
	for (auto It = Reports.CreateIterator(); It; ++It)
	{
		if (!Members.Contains(It.Key()) && Now - It.Value().At > ReportKeepSeconds)
		{
			It.RemoveCurrent();
		}
	}

	// A member with no report has no tier yet, or one still being built: not ready.
	// A window counts towards the length whether its clip has opened or not.
	const double AtTime = TimeAt(Now);
	bool bAllReady = true;
	bool bAnyReady = false;
	bool bAnyWindow = false;
	MembersLength = 0.0;
	for (const int32 Member : Members)
	{
		const FReport* R = Reports.Find(Member);
		if (R && R->bHasWindow)
		{
			bAnyWindow = true;
			MembersLength = FMath::Max(MembersLength, R->WindowEnd);
		}
		if (R && (R->bFailed || !MattersAt(*R, AtTime)))
		{
			continue;
		}
		if (!R || !R->bReady)
		{
			bAllReady = false;
			continue;
		}
		bAnyReady = true;
		if (!R->bHasWindow)
		{
			MembersLength = FMath::Max(MembersLength, R->Duration - R->Offset);
		}
	}
	Length = FixedLength > 0.0 ? FixedLength : MembersLength;
	// Where no clip of a timeline is on, its windows still say how long it is: the clock runs on
	// through the gap.
	bMembersReady = bAllReady && (bAnyReady || bAnyWindow);
}

FUnrealCanvasPunchSyncGroup::FClock FUnrealCanvasPunchSyncGroup::Advance(double Now, TConstArrayView<int32> Members)
{
	// Every surface dropped for a moment: nothing to run the clock for, and
	// nothing to stop it for either.
	if (Members.IsEmpty())
	{
		return Peek(Now);
	}
	// A new group is held from its first use.
	if (PhaseSince <= 0.0)
	{
		PhaseSince = Now;
	}
	UpdateMembers(Now, Members);

	// A member reopening (a new file, a swap to its TMV) holds everyone where they are.
	if (Phase != EPhase::Held && !bMembersReady)
	{
		Hold(TimeAt(Now), Now, TEXT("a member is not ready"));
	}

	// The longest clip has ended: every member goes back to its start together,
	// and the clock runs again once they are all there. A group that does not
	// loop pauses on its last moment instead, as a page video ends.
	if (Phase == EPhase::Running && Length > 0.0 && TimeAt(Now) >= Length)
	{
		if (bLoop)
		{
			Hold(0.0, Now, *FString::Printf(TEXT("wrapped at %.3fs"), Length));
		}
		else
		{
			bPlaying = false;
			Hold(LastTime(), Now, *FString::Printf(TEXT("ended at %.3fs"), Length));
		}
	}

	if (Phase != EPhase::Held || !bPlaying || !bMembersReady)
	{
		SettleSince = -1.0;
	}

	if (Phase == EPhase::Held && bPlaying && bMembersReady)
	{
		// The park is timed from when it is all that is left to wait for, not
		// from the hold: an open can take far longer than a park.
		if (SettleSince < 0.0)
		{
			SettleSince = Now;
		}
		bool bAllSettled = true;
		for (const int32 Member : Members)
		{
			const FReport* R = Reports.Find(Member);
			if (R && !R->bFailed && MattersAt(*R, Time) && !(R->Seq == Seq && R->bSettled))
			{
				bAllSettled = false;
			}
		}
		const bool bTimedOut = Now - SettleSince > SettleTimeoutSeconds;
		if (bAllSettled || bTimedOut)
		{
			UE_LOGF(LogUnrealCanvasPunchSync, Log, "sync group '%ls' starting at %.3fs, %d member(s) %ls %.0f ms after the hold",
				*Id, Time, Members.Num(), bAllSettled ? TEXT("parked") : TEXT("NOT all parked"), (Now - PhaseSince) * 1000.0);
			Phase = EPhase::Starting;
			++Seq;
			PhaseSince = Now;
			SettleSince = -1.0;
		}
	}
	else if (Phase == EPhase::Starting)
	{
		// Every member has answered this start, and every one asked to play has
		// moved: the clock takes up from the mean of where they are, so the
		// spread of their start delays splits either side of it.
		bool bAllAnswered = true;
		int32 Asked = 0;
		int32 Moved = 0;
		double SumAhead = 0.0;
		double MinAhead = TNumericLimits<double>::Max();
		double MaxAhead = TNumericLimits<double>::Lowest();
		for (const int32 Member : Members)
		{
			const FReport* R = Reports.Find(Member);
			if (!R || R->bFailed || !MattersAt(*R, Time))
			{
				continue;
			}
			if (R->Seq != Seq)
			{
				bAllAnswered = false;
				continue;
			}
			if (R->bAsked)
			{
				++Asked;
				if (R->bMoved)
				{
					// It has played on since it reported.
					const double Ahead = R->Ahead + (Now - R->At);
					++Moved;
					SumAhead += Ahead;
					MinAhead = FMath::Min(MinAhead, Ahead);
					MaxAhead = FMath::Max(MaxAhead, Ahead);
				}
			}
		}
		const bool bTimedOut = Now - PhaseSince > StartTimeoutSeconds;
		if ((bAllAnswered && Moved == Asked) || bTimedOut)
		{
			const double Mean = Moved > 0 ? SumAhead / Moved : 0.0;
			UE_LOGF(LogUnrealCanvasPunchSync, Log, "sync group '%ls' running from %.3fs: %d of %d moved after %.0f ms, spread %.0f ms%ls",
				*Id, Time + Mean, Moved, Asked, (Now - PhaseSince) * 1000.0,
				Moved > 0 ? (MaxAhead - MinAhead) * 1000.0 : 0.0, bTimedOut && Moved < Asked ? TEXT(" (timed out)") : TEXT(""));
			Time = FMath::Max(0.0, Time + Mean);
			AnchorAt = Now;
			Phase = EPhase::Running;
		}
	}

	FClock Out;
	Out.Time = TimeAt(Now);
	Out.Phase = Phase;
	Out.Seq = Seq;
	return Out;
}

void FUnrealCanvasPunchSyncGroup::Play(double Now)
{
	if (!bPlaying && !bLoop && Phase == EPhase::Held && Length > 0.0 && Time >= LastTime())
	{
		Hold(0.0, Now, TEXT("played from the end"));
	}
	// A held clock starts in Advance, once every member is ready and parked.
	bPlaying = true;
}

void FUnrealCanvasPunchSyncGroup::Pause(double Now)
{
	bPlaying = false;
	if (Phase != EPhase::Held)
	{
		Hold(WrappedTimeAt(Now), Now, TEXT("paused"));
	}
}

void FUnrealCanvasPunchSyncGroup::Seek(double Seconds, double Now)
{
	double Target = FMath::Max(0.0, Seconds);
	if (Length > 0.0)
	{
		Target = FMath::Min(Target, LastTime());
	}
	Hold(Target, Now, TEXT("seek"));
}

void FUnrealCanvasPunchSyncGroup::SetLength(double Seconds, double Now)
{
	FixedLength = FMath::IsFinite(Seconds) ? FMath::Max(0.0, Seconds) : 0.0;
	// At once, so a seek in the same command lands inside the length it sets, or the members' own
	// once cleared, not the old fixed one.
	Length = FixedLength > 0.0 ? FixedLength : MembersLength;
	// A running clock past the new end stops or wraps in Advance.
	if (Phase != EPhase::Running && Length > 0.0 && Time > LastTime())
	{
		Hold(LastTime(), Now, TEXT("the length was shortened"));
	}
}

double FUnrealCanvasPunchKeyedValue::Evaluate(double LocalSeconds) const
{
	if (Keys.IsEmpty())
	{
		return Constant;
	}
	if (LocalSeconds < Keys[0].Seconds)
	{
		return Keys[0].Value;
	}
	for (int32 Index = 1; Index < Keys.Num(); ++Index)
	{
		const FKey& After = Keys[Index];
		if (LocalSeconds < After.Seconds)
		{
			// Past the key before, so the span is not empty.
			const FKey& Before = Keys[Index - 1];
			return FMath::Lerp(Before.Value, After.Value, (LocalSeconds - Before.Seconds) / (After.Seconds - Before.Seconds));
		}
	}
	return Keys.Last().Value;
}

void FUnrealCanvasPunchLeadIn::Begin(uint32 Seq)
{
	Cancel();
	bMeasuring = true;
	MeasureSeq = Seq;
}

void FUnrealCanvasPunchLeadIn::Cancel()
{
	bMeasuring = false;
	Sum = 0.0;
	Count = 0;
}

bool FUnrealCanvasPunchLeadIn::Sample(uint32 Seq, double SinceTime, double Behind)
{
	if (!bMeasuring)
	{
		return false;
	}
	// The clock has been held, sought or wrapped since the lead-in began: this
	// reading is from another start.
	if (Seq != MeasureSeq)
	{
		Cancel();
		return false;
	}
	if (SinceTime >= SampleFromSeconds)
	{
		Sum += Behind;
		++Count;
	}
	if (SinceTime < SampleUntilSeconds || Count == 0)
	{
		return false;
	}
	LastError = Sum / Count;
	Seconds = FMath::Clamp(Seconds + LearnRate * LastError, 0.0, MaxSeconds);
	Cancel();
	return true;
}
