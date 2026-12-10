// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseTraceAnalyzer.h"

#include "Containers/ArrayView.h"

#include "TraceServices/Utils.h"

////////////////////////////////////////////////////////////////////////////////////////////////////

FBaseTraceAnalyzer::FBaseTraceAnalyzer(const FTraceExportOptions& InOptions)
	: Options(InOptions)
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FBaseTraceAnalyzer::PassesTimeFilter(double Time) const
{
	if (Options.TimeA >= 0.0 && Time < Options.TimeA)
	{
		return false;
	}
	if (Options.TimeB >= 0.0 && Time > Options.TimeB)
	{
		return false;
	}
	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FBaseTraceAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	++NumTotalEvents;

	switch (RouteId)
	{
	case RouteId_NewTrace:
		OnNewTrace(Context);
		break;
	case RouteId_StatsSpec:
		OnStatsSpec(Context);
		break;
	case RouteId_StatsEventBatch:
		OnStatsEventBatch(Context, /*bV2=*/false);
		break;
	case RouteId_StatsEventBatch2:
		OnStatsEventBatch(Context, /*bV2=*/true);
		break;
	case RouteId_DiagSession:
		// Session v1 uses attachment-based parsing; Session2 is cleaner.
		// For v1, extract what we can.
		break;
	case RouteId_DiagSession2:
		OnDiagnosticsSession2(Context);
		break;
	case RouteId_BeginFrame:
		OnBeginFrame(Context);
		break;
	case RouteId_EndFrame:
		OnEndFrame(Context);
		break;
	default:
		break;
	}

	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Stats
////////////////////////////////////////////////////////////////////////////////////////////////////

void FBaseTraceAnalyzer::OnStatsSpec(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;
	uint32 StatId = EventData.GetValue<uint32>("Id");

	FStatSpec& Spec = StatSpecs.FindOrAdd(StatId);

	if (!EventData.GetString("Name", Spec.Name))
	{
		// Legacy: name in attachment
		const uint8* Attachment = EventData.GetAttachment();
		if (Attachment)
		{
			Spec.Name = FString(reinterpret_cast<const ANSICHAR*>(Attachment));
		}
	}
	EventData.GetString("Group", Spec.Group);
	EventData.GetString("Description", Spec.Description);
	Spec.bIsFloatingPoint = EventData.GetValue<bool>("IsFloatingPoint");
	Spec.bIsResetEveryFrame = EventData.GetValue<bool>("ShouldClearEveryFrame");

	++NumStatsSpecs;
}

void FBaseTraceAnalyzer::OnStatsEventBatch(const FOnEventContext& Context, bool bV2)
{
	++NumStatsBatches;

	if (Options.bSummaryOnly)
	{
		// Summary mode needs only the op count. The shared walk advances the buffer identically to
		// the emit path (so a malformed payload is detected the same way); a throwaway cycle
		// accumulator stands in for the unused per-thread state.
		uint64 LastCycle = 0;
		const int64 TrailingBytes = TraceAnalysisCore::WalkStatsEventBatch(Context, bV2, LastCycle,
			[this](const TraceAnalysisCore::FDecodedStatOp& /*Op*/)
			{
				++NumStatsOps;
			});
		if (TrailingBytes != 0)
		{
			UE_LOGF(LogTraceExport, Warning, "Stats batch buffer mismatch (summary): %lld bytes remaining", TrailingBytes);
		}
		return;
	}

	uint32 ThreadId = TraceAnalysisCore::GetThreadIdField(Context);
	FThreadState& ThreadState = GetThreadState(ThreadId);

	// The shared walk owns the byte decode; the export frontend keeps the decoded value typed (no promotion),
	// counts every op, then applies the time and counter-name filters before formatting each
	// surviving op for its subclass emitter. Counting, filtering, and unknown-name formatting are
	// frontend policy, not the decoder's.
	const int64 TrailingBytes = TraceAnalysisCore::WalkStatsEventBatch(Context, bV2, ThreadState.LastCycle,
		[this, ThreadId](const TraceAnalysisCore::FDecodedStatOp& Op)
		{
			++NumStatsOps;

			if (!PassesTimeFilter(Op.Time))
			{
				return;
			}

			// Resolve stat name
			const FStatSpec* Spec = StatSpecs.Find(Op.StatId);
			FString StatName;
			FString GroupName;
			if (Spec)
			{
				StatName = Spec->Name;
				GroupName = Spec->Group;
			}
			else
			{
				StatName = FString::Printf(TEXT("Unknown_%u"), Op.StatId);
			}

			// Apply counter name filter (unified: matches both Stats-sourced and Counters-channel events)
			if (!Options.CounterFilter.IsEmpty())
			{
				if (!StatName.Contains(Options.CounterFilter))
				{
					return;
				}
			}

			FStatEventValue Event;
			Event.Time = Op.Time;
			Event.ThreadId = ThreadId;
			Event.StatId = Op.StatId;
			Event.Name = MoveTemp(StatName);
			Event.Group = MoveTemp(GroupName);
			Event.OpType = Op.Op;
			Event.ValueType = Op.bIsFloat ? ETraceCounterValueType::Type_Double : ETraceCounterValueType::Type_Int64;
			if (Event.ValueType == ETraceCounterValueType::Type_Double)
			{
				Event.DoubleValue = Op.DoubleValue;
			}
			else
			{
				Event.Int64Value = Op.IntValue;
			}
			OnProcessedStatsEventBatch(Event);
		});

	if (TrailingBytes != 0)
	{
		UE_LOGF(LogTraceExport, Warning, "Stats batch buffer mismatch: %lld bytes remaining", TrailingBytes);
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////

FBaseTraceAnalyzer::FThreadState& FBaseTraceAnalyzer::GetThreadState(uint32 ThreadId)
{
	TSharedPtr<FThreadState>& Slot = ThreadStates.FindOrAdd(ThreadId);
	if (!Slot.IsValid())
	{
		Slot = MakeShared<FThreadState>();
	}
	return *Slot;
}
