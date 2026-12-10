// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogQuery.h"
#include "Algo/Reverse.h"

namespace
{
	bool RefMatches(const FNavLogWidgetRef& Ref, const FString& NeedleLower)
	{
		return Ref.ClassName.ToLower().Contains(NeedleLower)
			|| Ref.DebugName.ToLower().Contains(NeedleLower);
	}
}

namespace NavLogQuery
{
	bool IsValidEventType(const FString& EventTypeFilter)
	{
		const FString Name = EventTypeFilter.TrimStartAndEnd();
		if (Name.IsEmpty()) { return true; }
		for (int32 Type = 0; Type <= (int32)ENavLogEventType::FocusLost; ++Type)
		{
			if (Name.Equals(NavLogTypes::EventTypeName((ENavLogEventType)Type), ESearchCase::IgnoreCase)) { return true; }
		}
		return false;
	}

	bool IsValidFocusCause(const FString& FocusCauseFilter)
	{
		static const TCHAR* const Causes[] = { TEXT("Mouse"), TEXT("Navigation"), TEXT("SetDirectly"),
			TEXT("Cleared"), TEXT("OtherWidgetLostFocus"), TEXT("WindowActivate") };
		const FString Name = FocusCauseFilter.TrimStartAndEnd();
		if (Name.IsEmpty()) { return true; }
		for (const TCHAR* Cause : Causes)
		{
			if (Name.Equals(Cause, ESearchCase::IgnoreCase)) { return true; }
		}
		return false;
	}

	bool RecordMatchesWidget(const FNavLogRecord& R, const FString& NameFilterLower)
	{
		if (NameFilterLower.IsEmpty()) { return true; }
		if (RefMatches(R.NewWidget, NameFilterLower) || RefMatches(R.OldWidget, NameFilterLower)
			|| RefMatches(R.SourceWidget, NameFilterLower) || RefMatches(R.DestinationWidget, NameFilterLower)
			|| RefMatches(R.HandlerWidget, NameFilterLower))
		{ return true; }
		for (const FNavLogWidgetRef& P : R.NewWidgetPath) { if (RefMatches(P, NameFilterLower)) return true; }
		return false;
	}

	TArray<FNavLogRecord> FilterEvents(const TArray<FNavLogRecord>& NewestFirst,
		const FString& WidgetNameFilter, const FString& EventTypeFilter,
		const FString& FocusCauseFilter, int32 UserIndex, int32 MaxCount)
	{
		const FString NameLower = WidgetNameFilter.ToLower();
		const FString TypeFilter = EventTypeFilter.TrimStartAndEnd();
		const FString CauseFilter = FocusCauseFilter.TrimStartAndEnd();
		TArray<FNavLogRecord> Out;
		for (const FNavLogRecord& R : NewestFirst)
		{
			if (UserIndex >= 0 && R.UserIndex != UserIndex) { continue; }
			if (!TypeFilter.IsEmpty() && !FString(NavLogTypes::EventTypeName(R.EventType)).Equals(TypeFilter, ESearchCase::IgnoreCase)) { continue; }
			if (!CauseFilter.IsEmpty() && !R.FocusCause.Equals(CauseFilter, ESearchCase::IgnoreCase)) { continue; }
			if (!RecordMatchesWidget(R, NameLower)) { continue; }
			Out.Add(R);
			if (MaxCount > 0 && Out.Num() >= MaxCount) { break; }
		}
		return Out;
	}

	TArray<FNavLogTimelineEntry> BuildTimeline(const TArray<FNavLogRecord>& NewestFirst,
		const FString& EventTypeFilter, const FString& FocusCauseFilter, int32 UserIndex, int32 MaxCount)
	{
		const FString TypeFilter = EventTypeFilter.TrimStartAndEnd();
		const FString CauseFilter = FocusCauseFilter.TrimStartAndEnd();
		TArray<FNavLogTimelineEntry> Out;
		for (const FNavLogRecord& R : NewestFirst)
		{
			if (UserIndex >= 0 && R.UserIndex != UserIndex) { continue; }
			if (!TypeFilter.IsEmpty()
				&& !FString(NavLogTypes::EventTypeName(R.EventType)).Equals(TypeFilter, ESearchCase::IgnoreCase))
			{ continue; }
			if (!CauseFilter.IsEmpty() && !R.FocusCause.Equals(CauseFilter, ESearchCase::IgnoreCase)) { continue; }

			FNavLogTimelineEntry E;
			E.Seq = R.Seq; E.FrameCounter = R.FrameCounter; E.TimeSeconds = R.TimeSeconds;
			E.UserIndex = R.UserIndex; E.EventType = R.EventType; E.FocusCause = R.FocusCause;
			E.KeyName = R.KeyName.ToString(); E.NavDirection = R.NavDirection;
			E.bHasContext = R.Context.Num() > 0;
			switch (R.EventType)
			{
			case ENavLogEventType::AttemptNavigation:
				E.FromLeaf = R.SourceWidget.DebugName; E.ToLeaf = R.DestinationWidget.DebugName; break;
			case ENavLogEventType::Input:
				E.FromLeaf = FString(); E.ToLeaf = R.HandlerWidget.DebugName; break;
			default: // focus events
				E.FromLeaf = R.OldWidget.DebugName; E.ToLeaf = R.NewWidget.DebugName; break;
			}
			Out.Add(MoveTemp(E));
			if (MaxCount > 0 && Out.Num() >= MaxCount) { break; }
		}
		Algo::Reverse(Out); // newest-first collection -> chronological oldest->newest
		return Out;
	}

	FFocusPathResult BuildResultFromFocusIndex(const TArray<FNavLogRecord>& NewestFirst, int32 FocusIdx)
	{
		FFocusPathResult Result;
		if (!NewestFirst.IsValidIndex(FocusIdx)) { return Result; }

		Result.bFound = true;
		Result.FocusRecord = NewestFirst[FocusIdx];
		Result.Context = Result.FocusRecord.Context;
		Result.Callstack = Result.FocusRecord.Callstack;
		const int32 FocusUser = Result.FocusRecord.UserIndex;

		// Walk newer->older (indices increasing past FocusIdx) for the nearest same-user
		// AttemptNavigation and Input within +/-1 frame.
		const int64 Frame = Result.FocusRecord.FrameCounter;
		bool bFoundNav = false, bFoundInput = false;
		for (int32 i = FocusIdx + 1; i < NewestFirst.Num(); ++i)
		{
			const FNavLogRecord& R = NewestFirst[i];
			if (R.UserIndex != FocusUser) { continue; }
			if (FMath::Abs((int64)(R.FrameCounter - Frame)) > 1) { break; }
			if (!bFoundNav && R.EventType == ENavLogEventType::AttemptNavigation)
			{ Result.NavigationRecord = R; bFoundNav = true; }
			else if (!bFoundInput && R.EventType == ENavLogEventType::Input)
			{ Result.InputRecord = R; bFoundInput = true; }
			if (bFoundNav && bFoundInput) { break; }
		}

		Result.bCorrelationAmbiguous =
			(Result.FocusRecord.FocusCause == TEXT("Navigation") && !bFoundNav);

		Result.Summary = FString::Printf(
			TEXT("%s received focus (cause=%s)%s%s"),
			*Result.FocusRecord.NewWidget.DebugName,
			*Result.FocusRecord.FocusCause,
			bFoundNav ? *FString::Printf(TEXT(" via %s navigation"), *Result.NavigationRecord.NavDirection) : TEXT(""),
			bFoundInput ? *FString::Printf(TEXT(" from key %s"), *Result.InputRecord.KeyName.ToString()) : TEXT(""));
		return Result;
	}

	FFocusPathResult ReconstructPath(const TArray<FNavLogRecord>& NewestFirst,
		const FString& WidgetName, int32 OccurrenceFromEnd)
	{
		const FString NameLower = WidgetName.ToLower();

		// Find the Nth-from-newest FocusReceived whose NewWidget (or path) matches.
		int32 Seen = 0; int32 FocusIdx = INDEX_NONE;
		for (int32 i = 0; i < NewestFirst.Num(); ++i)
		{
			const FNavLogRecord& R = NewestFirst[i];
			if (R.EventType == ENavLogEventType::FocusReceived
				&& (RefMatches(R.NewWidget, NameLower)
					|| R.NewWidgetPath.ContainsByPredicate([&](const FNavLogWidgetRef& P){ return RefMatches(P, NameLower); })))
			{
				if (Seen == OccurrenceFromEnd) { FocusIdx = i; break; }
				++Seen;
			}
		}
		if (FocusIdx == INDEX_NONE) { return FFocusPathResult{}; }
		return BuildResultFromFocusIndex(NewestFirst, FocusIdx);
	}

	FFocusPathResult ReconstructBySeq(const TArray<FNavLogRecord>& NewestFirst, int64 Seq)
	{
		int32 Idx = INDEX_NONE;
		for (int32 i = 0; i < NewestFirst.Num(); ++i)
		{
			if (NewestFirst[i].Seq == Seq) { Idx = i; break; }
		}
		if (Idx == INDEX_NONE) { return FFocusPathResult{}; }

		if (NewestFirst[Idx].EventType == ENavLogEventType::FocusReceived)
		{
			return BuildResultFromFocusIndex(NewestFirst, Idx);
		}

		// Non-focus record: return it bare (no causal correlation).
		FFocusPathResult Result;
		Result.bFound = true;
		Result.FocusRecord = NewestFirst[Idx];
		Result.Context = Result.FocusRecord.Context;
		Result.Callstack = Result.FocusRecord.Callstack;
		Result.Summary = FString::Printf(TEXT("Event seq %lld: %s (not a FocusReceived; no causal correlation)."),
			Seq, NavLogTypes::EventTypeName(Result.FocusRecord.EventType));
		return Result;
	}
}
