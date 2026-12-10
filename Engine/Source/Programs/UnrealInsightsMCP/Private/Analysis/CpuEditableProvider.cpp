// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CpuEditableProvider.h"

#include "TraceExport.h"

namespace TraceAnalysisCore
{

void FCpuEditableProvider::AddThread(uint32 Id, const TCHAR* Name, EThreadPriority Priority)
{
	// Name is always nullptr here -- the CpuProfiler analyzer calls AddThread for fault tolerance but
	// carries no thread names. Real names arrive via the analyzers' OnThreadInfo -> SetThreadName.
	if (!Threads.Contains(Id))
	{
		Threads.Add(Id, MakeUnique<FThread>(Id, this));
	}
}

uint32 FCpuEditableProvider::AddTimer(TraceServices::ETimingProfilerTimerType Type)
{
	if (Type == TraceServices::ETimingProfilerTimerType::CPU)
	{
		return AddTimerInternal(FStringView());
	}
	return 0;
}

uint32 FCpuEditableProvider::AddCpuTimer(FStringView Name, const TCHAR* File, uint32 Line)
{
	return AddTimerInternal(Name);
}

uint32 FCpuEditableProvider::AddTimerInternal(FStringView Name)
{
	TOptional<FString> TimerName;
	if (!Name.IsEmpty())
	{
		TimerName.Emplace(FString(Name));
	}

	uint32 TimerId = TimerNames.Add(TimerName);

	if (!Name.IsEmpty() && TimerInfoMap)
	{
		FTimerInfo Info;
		Info.Name = FString(Name);
		Info.TimerId = TimerId;
		TimerInfoMap->Add(TimerId, MoveTemp(Info));
	}

	// CLI: count the spec (summary + progress).
	if (NumCpuSpecs)
	{
		++(*NumCpuSpecs);
	}

	return TimerId;
}

void FCpuEditableProvider::SetTimerName(uint32 TimerId, FStringView Name)
{
	check(TimerId < uint32(TimerNames.Num()));
	TimerNames[TimerId].Emplace(FString(Name));

	// Server: keep the session's timer-info map in sync with the late-arriving name.
	if (TimerInfoMap)
	{
		FTimerInfo& Info = TimerInfoMap->FindOrAdd(TimerId);
		Info.Name = FString(Name);
		Info.TimerId = TimerId;
	}
}

uint32 FCpuEditableProvider::AddMetadata(uint32 MainTimerId, TArray<uint8>&& Metadata)
{
	uint32 MetadataId = Metadatas.Num();
	Metadatas.Add({ MoveTemp(Metadata), MainTimerId });
	return ~MetadataId;
}

void FCpuEditableProvider::SetMetadata(uint32 MetadataTimerId, TArray<uint8>&& Metadata)
{
	if (int32(MetadataTimerId) < 0)
	{
		const uint32 MetadataIndex = ~MetadataTimerId;
		if (MetadataIndex < uint32(Metadatas.Num()))
		{
			Metadatas[MetadataIndex].Payload = MoveTemp(Metadata);
		}
	}
}

void FCpuEditableProvider::SetMetadata(uint32 MetadataTimerId, TArray<uint8>&& Metadata, uint32 NewTimerId)
{
	if (int32(MetadataTimerId) < 0)
	{
		const uint32 MetadataIndex = ~MetadataTimerId;
		if (MetadataIndex < uint32(Metadatas.Num()))
		{
			Metadatas[MetadataIndex] = { MoveTemp(Metadata), NewTimerId };
		}
	}
}

void FCpuEditableProvider::ResolveRetainedMetadataTimerIds()
{
	if (ScopeEvents == nullptr)
	{
		return;
	}

	TMap<uint32, TArray<FScopeEvent>> Resolved;
	Resolved.Reserve(ScopeEvents->Num());
	for (TPair<uint32, TArray<FScopeEvent>>& Pair : *ScopeEvents)
	{
		for (FScopeEvent& Event : Pair.Value)
		{
			Event.ParentTimerId = ResolveParentTimerId(Event.ParentTimerId);
		}

		const uint32 ResolvedTimerId = ResolveScopeTimerId(Pair.Key);
		TArray<FScopeEvent>& Destination = Resolved.FindOrAdd(ResolvedTimerId);
		if (Destination.IsEmpty())
		{
			Destination = MoveTemp(Pair.Value);
		}
		else
		{
			Destination.Append(MoveTemp(Pair.Value));
		}
	}
	*ScopeEvents = MoveTemp(Resolved);
}

TArrayView<uint8> FCpuEditableProvider::GetEditableMetadata(uint32 TimerId)
{
	if (int32(TimerId) >= 0)
	{
		return TArrayView<uint8>();
	}

	uint32 MetadataIndex = ~TimerId;
	if (MetadataIndex >= uint32(Metadatas.Num()))
	{
		return TArrayView<uint8>();
	}

	return Metadatas[MetadataIndex].Payload;
}

TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>&
FCpuEditableProvider::GetCpuThreadEditableTimeline(uint32 ThreadId)
{
	TUniquePtr<FThread>* Found = Threads.Find(ThreadId);
	if (Found)
	{
		return *(Found->Get());
	}
	return *Threads.Add(ThreadId, MakeUnique<FThread>(ThreadId, this));
}

const FString* FCpuEditableProvider::LookupTimerName(uint32 TimerId) const
{
	// A negative int32 is a metadata entry (~MetadataId); resolve to its main timer id.
	if (int32(TimerId) < 0)
	{
		uint32 MetadataIndex = ~TimerId;
		if (MetadataIndex < uint32(Metadatas.Num()))
		{
			TimerId = Metadatas[MetadataIndex].TimerId;
		}
		else
		{
			return nullptr;
		}
	}

	if (TimerId < uint32(TimerNames.Num()) && TimerNames[TimerId].IsSet())
	{
		return &TimerNames[TimerId].GetValue();
	}
	return nullptr;
}

const FString* FCpuEditableProvider::LookupThreadName(uint32 ThreadId) const
{
	return ThreadNames.Find(ThreadId);
}

void FCpuEditableProvider::SetThreadName(uint32 ThreadId, const TCHAR* Name)
{
	ThreadNames.Add(ThreadId, Name);
}

void FCpuEditableProvider::SetCurrentFrameNum(uint32 FrameNum)
{
	CurrentFrameNum = FrameNum;
}

uint32 FCpuEditableProvider::ResolveScopeTimerId(uint32 RawTimerId) const
{
	if (int32(RawTimerId) < 0)
	{
		uint32 MetadataIndex = ~RawTimerId;
		if (MetadataIndex < uint32(Metadatas.Num()))
		{
			return Metadatas[MetadataIndex].TimerId;
		}
	}
	return RawTimerId;
}

uint32 FCpuEditableProvider::ResolveParentTimerId(uint32 RawTimerId) const
{
	if (int32(RawTimerId) < 0)
	{
		uint32 MetadataIndex = ~RawTimerId;
		if (MetadataIndex < uint32(Metadatas.Num()))
		{
			return Metadatas[MetadataIndex].TimerId;
		}
		return 0;
	}
	return RawTimerId;
}

void FCpuEditableProvider::TryAppendCsvFrameNumber(const FScopeEntry& Entry)
{
	// Only a metadata-carrying timer index (~MetadataId, negative as int32) can hold a breadcrumb.
	if (!CsvFrameNumbers || int32(Entry.TimerId) >= 0)
	{
		return;
	}

	const FString* TimerName = LookupTimerName(Entry.TimerId);
	if (!TimerName || *TimerName != TEXT("Frame"))
	{
		return;
	}

	const uint32 MetadataIndex = ~Entry.TimerId;
	if (MetadataIndex >= uint32(Metadatas.Num()))
	{
		return;
	}

	const TArray<uint8>& Payload = Metadatas[MetadataIndex].Payload;
	// The RHI Frame breadcrumb payload is two sequential CBOR uints:
	//   Field 0: "Frame Number"     (engine frame counter)
	//   Field 1: "Csv Frame Number"
	// Skip the first value, then read the second.
	int32 ReadOffset = 0;
	uint64 CsvFrameNum = 0;
	if (SkipCborPrimitive(Payload.GetData(), Payload.Num(), ReadOffset) &&
		DecodeCborUint(Payload.GetData(), Payload.Num(), ReadOffset, CsvFrameNum))
	{
		CsvFrameNumbers->Add({ Entry.StartTime, static_cast<int64>(CsvFrameNum) });
	}
}

void FCpuEditableProvider::FThread::AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event)
{
	FScopeEntry Entry;
	Entry.TimerId = Event.TimerIndex;
	Entry.StartTime = StartTime;
	ScopeStack.Push(Entry);
}

void FCpuEditableProvider::FThread::AppendEndEvent(double EndTime)
{
	if (ScopeStack.IsEmpty())
	{
		return;
	}

	FScopeEntry Entry = ScopeStack.Pop();

	if (Provider->Policy == ERetentionPolicy::RetainInSession)
	{
		AppendEndEventRetain(Entry, EndTime);
	}
	else
	{
		AppendEndEventStream(Entry, EndTime);
	}
}

void FCpuEditableProvider::FThread::AppendEndEventRetain(const FScopeEntry& Entry, double EndTime)
{
	double Duration = EndTime - Entry.StartTime;
	double ExclusiveDuration = Duration - Entry.ChildInclusiveTime;

	// Clamp negative/non-finite values from timestamp edge cases.
	if (Duration < 0.0 || !FMath::IsFinite(Duration))
	{
		Duration = 0.0;
	}
	if (ExclusiveDuration < 0.0 || !FMath::IsFinite(ExclusiveDuration))
	{
		ExclusiveDuration = 0.0;
	}

	// This scope's (clamped) duration contributes to the parent's child time -- unconditionally.
	if (!ScopeStack.IsEmpty())
	{
		ScopeStack.Last().ChildInclusiveTime += Duration;
	}

	// Filed under the raw timer indices: a scope with metadata can end before its metadata event is
	// analyzed, so ~MetadataIds are resolved once after analysis; see ResolveRetainedMetadataTimerIds().
	const uint32 RawTimerId = Entry.TimerId;
	const uint32 ParentTimerId = ScopeStack.IsEmpty() ? 0 : ScopeStack.Last().TimerId;

	FScopeEvent ScopeEvent;
	ScopeEvent.StartTime = Entry.StartTime;
	ScopeEvent.Duration = Duration;
	ScopeEvent.ExclusiveDuration = ExclusiveDuration;
	ScopeEvent.ThreadId = ThreadId;
	ScopeEvent.Depth = ScopeStack.Num();
	ScopeEvent.ParentTimerId = ParentTimerId;

	if (Provider->ScopeEvents)
	{
		Provider->ScopeEvents->FindOrAdd(RawTimerId).Add(ScopeEvent);
	}

	// CSV frame-number opt-in (trace_open include_csv_frames): the same shared CBOR walk the CLI
	// CsvFrames path uses, WITHOUT its scope suppression -- the FScopeEvent above is still retained
	// and every other CPU tool is unaffected. No-op unless the session wired CsvFrameNumbers.
	Provider->TryAppendCsvFrameNumber(Entry);
}

void FCpuEditableProvider::FThread::AppendEndEventStream(const FScopeEntry& Entry, double EndTime)
{
	if (Provider->NumCpuEvents)
	{
		++(*Provider->NumCpuEvents);
	}

	// Summary-only still counts the event above, but emits nothing.
	if (Provider->Options && Provider->Options->bSummaryOnly)
	{
		return;
	}

	double Duration = EndTime - Entry.StartTime;

	// TimeA/TimeB range filter (gates on the scope's start time).
	if (Provider->Options)
	{
		if (Provider->Options->TimeA >= 0.0 && Entry.StartTime < Provider->Options->TimeA)
		{
			return;
		}
		if (Provider->Options->TimeB >= 0.0 && Entry.StartTime > Provider->Options->TimeB)
		{
			return;
		}
	}

	const uint32 ResolvedTimerId = Provider->ResolveScopeTimerId(Entry.TimerId);

	// -timers name filter.
	if (Provider->Options && !Provider->Options->TimerFilter.IsEmpty())
	{
		const FString* TimerName = Provider->LookupTimerName(Entry.TimerId);
		if (!TimerName || !TimerName->Contains(Provider->Options->TimerFilter))
		{
			return;
		}
	}

	// CsvFrames breadcrumb path: capture only the "Frame" scope's CSV frame number (the shared
	// walk), and drop every scope (including "Frame") from ScopeGroups -- CsvFrames output is just
	// csv_frame_number records. The suppression belongs to THIS pop path alone.
	if (Provider->Options && Provider->Options->bWantCsvFrameNumbers)
	{
		Provider->TryAppendCsvFrameNumber(Entry);
		return; // In CsvFrames mode, never add to ScopeGroups.
	}

	if (Provider->ScopeGroups)
	{
		FScopeGroupKey Key;
		Key.ThreadId = ThreadId;
		Key.SpecId = ResolvedTimerId;

		// Resolve parent from the scope stack (after the pop, the top is the parent).
		uint32 ParentSpecId = 0;
		if (!ScopeStack.IsEmpty())
		{
			ParentSpecId = Provider->ResolveParentTimerId(ScopeStack.Last().TimerId);
		}

		// A kept scope's (unclamped) duration contributes to its parent's child-inclusive time. A
		// filtered-out scope (returned above) does NOT -- this is the filter-gated accumulation.
		if (!ScopeStack.IsEmpty())
		{
			ScopeStack.Last().ChildInclusiveTime += Duration;
		}

		FScopeDataPoint Point;
		Point.Time = Entry.StartTime;
		Point.Duration = Duration;
		Point.ChildInclusiveTime = Entry.ChildInclusiveTime;
		Point.Depth = ScopeStack.Num();
		Point.FrameNum = Provider->CurrentFrameNum;
		Point.ParentSpecId = ParentSpecId;
		Point.ResolvedTimerId = ResolvedTimerId;
		Point.ThreadId = ThreadId;
		Provider->ScopeGroups->FindOrAdd(Key).Add(Point);

		// Pass the new data point through to the analyzer's streaming callback (TimingEvents mode).
		if (Provider->ScopeDataPointCallback.IsSet())
		{
			Provider->ScopeDataPointCallback(Point);
		}
	}
}

} // namespace TraceAnalysisCore
