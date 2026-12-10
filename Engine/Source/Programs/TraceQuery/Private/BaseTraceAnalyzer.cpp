// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseTraceAnalyzer.h"

#include "Containers/ArrayView.h"

// Public TraceServices utilities (LegacyAttachmentArray, LegacyAttachmentString)
#include "TraceServices/Utils.h"

////////////////////////////////////////////////////////////////////////////////////////////////////

FBaseTraceAnalyzer::FBaseTraceAnalyzer(const FTraceQueryOptions& InOptions)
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
		// Still need to count operations for summary
		TArrayView<const uint8> DataView = TraceServices::FTraceAnalyzerUtils::LegacyAttachmentArray("Data", Context);
		const uint8* BufferPtr = DataView.GetData();
		const uint8* BufferEnd = BufferPtr + DataView.Num();
		while (BufferPtr < BufferEnd)
		{
			uint64 DecodedIdAndOp = TraceQueryLocal::Decode7bit(BufferPtr);
			uint8 Op = DecodedIdAndOp & 0x7;
			TraceQueryLocal::Decode7bit(BufferPtr); // CycleDiff
			// Skip value
			EOpType SummaryOp = static_cast<EOpType>(Op);
			if (SummaryOp == EOpType::AddInteger || SummaryOp == EOpType::SetInteger)
			{
				TraceQueryLocal::DecodeZigZag(BufferPtr);
			}
			else if (SummaryOp == EOpType::AddFloat || SummaryOp == EOpType::SetFloat)
			{
				BufferPtr += sizeof(double);
			}
			// Op 0 (Inc) and 1 (Dec) have no value payload
			++NumStatsOps;
		}
		if (BufferPtr != BufferEnd)
		{
			UE_LOGF(LogTraceQuery, Warning, "Stats batch buffer mismatch (summary): %lld bytes remaining", (int64)(BufferEnd - BufferPtr));
		}
		return;
	}

	// Decode logic ported from StatsTraceAnalysis.cpp:189-274
	uint32 ThreadId = TraceQueryLocal::GetThreadIdField(Context);
	FThreadState& ThreadState = GetThreadState(ThreadId);

	const uint64 BaseTimestamp = Context.EventTime.AsCycle64() - Context.EventTime.GetTimestamp();

	TArrayView<const uint8> DataView = TraceServices::FTraceAnalyzerUtils::LegacyAttachmentArray("Data", Context);
	const uint8* BufferPtr = DataView.GetData();
	const uint8* BufferEnd = BufferPtr + DataView.Num();

	while (BufferPtr < BufferEnd)
	{
		uint64 DecodedIdAndOp = TraceQueryLocal::Decode7bit(BufferPtr);
		uint32 StatId = static_cast<uint32>(DecodedIdAndOp >> 3);
		uint8 Op = DecodedIdAndOp & 0x7;
		uint64 CycleDiff = TraceQueryLocal::Decode7bit(BufferPtr);

		if (bV2)
		{
			if (CycleDiff >= BaseTimestamp)
			{
				ThreadState.LastCycle = 0;
			}
		}

		uint64 Cycle = ThreadState.LastCycle + CycleDiff;
		double Time = Context.EventTime.AsSeconds(Cycle);
		ThreadState.LastCycle = Cycle;

		// Decode value
		double FloatValue = 0.0;
		int64 IntValue = 0;
		ETraceCounterValueType ValueType = ETraceCounterValueType::Type_Int64;

		EOpType OpType = static_cast<EOpType>(Op);
		switch (OpType)
		{
		case EOpType::Increment:
			IntValue = 1;
			break;
		case EOpType::Decrement:
			IntValue = -1;
			break;
		case EOpType::AddInteger:
			IntValue = TraceQueryLocal::DecodeZigZag(BufferPtr);
			break;
		case EOpType::SetInteger:
			IntValue = TraceQueryLocal::DecodeZigZag(BufferPtr);
			break;
		case EOpType::AddFloat:
			ValueType = ETraceCounterValueType::Type_Double;
			memcpy(&FloatValue, BufferPtr, sizeof(double));
			BufferPtr += sizeof(double);
			break;
		case EOpType::SetFloat:
			ValueType = ETraceCounterValueType::Type_Double;
			memcpy(&FloatValue, BufferPtr, sizeof(double));
			BufferPtr += sizeof(double);
			break;
		}

		++NumStatsOps;

		if (!PassesTimeFilter(Time))
		{
			continue;
		}

		// Resolve stat name
		const FStatSpec* Spec = StatSpecs.Find(StatId);
		FString StatName;
		FString GroupName;
		if (Spec)
		{
			StatName = Spec->Name;
			GroupName = Spec->Group;
		}
		else
		{
			StatName = FString::Printf(TEXT("Unknown_%u"), StatId);
		}

		// Apply counter name filter (unified: matches both Stats-sourced and Counters-channel events)
		if (!Options.CounterFilter.IsEmpty())
		{
			if (!StatName.Contains(Options.CounterFilter))
			{
				continue;
			}
		}

		FStatEventValue Event;
		Event.Time = Time;
		Event.ThreadId = ThreadId;
		Event.StatId = StatId;
		Event.Name = MoveTemp(StatName);
		Event.Group = MoveTemp(GroupName);
		Event.OpType = OpType;
		Event.ValueType = ValueType;
		if (Event.ValueType == ETraceCounterValueType::Type_Double)
		{	
			Event.DoubleValue = FloatValue;
		}
		else
		{
			Event.Int64Value = IntValue;
		}
		OnProcessedStatsEventBatch(Event);
	}

	if (BufferPtr != BufferEnd)
	{
		UE_LOGF(LogTraceQuery, Warning, "Stats batch buffer mismatch: %lld bytes remaining", (int64)(BufferEnd - BufferPtr));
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
