// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceQueryShared.h"

#include "Containers/ArrayView.h"

// Public TraceServices utilities (LegacyAttachmentArray, LegacyAttachmentString)
#include "TraceServices/Utils.h"

#include <stdio.h>

////////////////////////////////////////////////////////////////////////////////////////////////////
// FTraceQueryCpuProfilerProvider
////////////////////////////////////////////////////////////////////////////////////////////////////

const FString* FTraceQueryCpuProfilerProvider::LookupTimerName(uint32 TimerId) const
{
	// Handle metadata bit-inversion: negative int32 means metadata entry
	if (int32(TimerId) < 0)
	{
		uint32 MetaIdx = ~TimerId;
		if (MetaIdx < uint32(Metadatas.Num()))
		{
			TimerId = Metadatas[MetaIdx].TimerId;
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

const FString* FTraceQueryCpuProfilerProvider::LookupThreadName(uint32 ThreadId) const
{
	return ThreadNames.Find(ThreadId);
}

void FTraceQueryCpuProfilerProvider::SetThreadName(uint32 ThreadId, const TCHAR* Name)
{
	ThreadNames.Add(ThreadId, Name);
}

void FTraceQueryCpuProfilerProvider::SetCurrentFrameNum(uint32 FrameNum)
{
	CurrentFrameNum = FrameNum;
}

void FTraceQueryCpuProfilerProvider::AddThread(uint32 Id, const TCHAR* Name, EThreadPriority Priority)
{
	// Note: Name is always nullptr here  --  the CpuProfiler analyzer calls AddThread for fault
	// tolerance but doesn't have thread names. Real names arrive via FJsonTraceAnalyzer::OnThreadInfo.
	if (!Threads.Contains(Id))
	{
		Threads.Add(Id, MakeUnique<FThread>(Id, this));
	}
}

uint32 FTraceQueryCpuProfilerProvider::AddTimer(TraceServices::ETimingProfilerTimerType Type)
{
	if (Type == TraceServices::ETimingProfilerTimerType::CPU)
	{
		return AddTimerInternal(FStringView());
	}
	return 0;
}

uint32 FTraceQueryCpuProfilerProvider::AddCpuTimer(FStringView Name, const TCHAR* File, uint32 Line)
{
	return AddTimerInternal(Name);
}

uint32 FTraceQueryCpuProfilerProvider::AddTimerInternal(FStringView Name)
{
	TOptional<FString> TimerName;
	if (!Name.IsEmpty())
	{
		TimerName.Emplace(FString(Name));
	}

	uint32 TimerId = TimerNames.Add(TimerName);

	if (NumCpuSpecs)
	{
		++(*NumCpuSpecs);
	}

	return TimerId;
}

void FTraceQueryCpuProfilerProvider::SetTimerName(uint32 TimerId, FStringView Name)
{
	check(TimerId < uint32(TimerNames.Num()));
	TimerNames[TimerId].Emplace(FString(Name));
}

uint32 FTraceQueryCpuProfilerProvider::AddMetadata(uint32 MainTimerId, TArray<uint8>&& Metadata)
{
	uint32 MetadataId = Metadatas.Num();
	Metadatas.Add({ MoveTemp(Metadata), MainTimerId });
	return ~MetadataId;
}

TArrayView<uint8> FTraceQueryCpuProfilerProvider::GetEditableMetadata(uint32 TimerId)
{
	if (int32(TimerId) >= 0)
	{
		return TArrayView<uint8>();
	}

	uint32 MetaIdx = ~TimerId;
	if (MetaIdx >= uint32(Metadatas.Num()))
	{
		return TArrayView<uint8>();
	}

	return Metadatas[MetaIdx].Payload;
}

TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>& FTraceQueryCpuProfilerProvider::GetCpuThreadEditableTimeline(uint32 ThreadId)
{
	TUniquePtr<FThread>* Found = Threads.Find(ThreadId);
	if (Found)
	{
		return *(Found->Get());
	}
	return *Threads.Add(ThreadId, MakeUnique<FThread>(ThreadId, this));
}

void FTraceQueryCpuProfilerProvider::FThread::AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event)
{
	FScopeEnter Entry;
	Entry.TimerId = Event.TimerIndex;
	Entry.StartTime = StartTime;
	ScopeStack.Push(Entry);
}

void FTraceQueryCpuProfilerProvider::FThread::AppendEndEvent(double EndTime)
{
	if (ScopeStack.IsEmpty())
	{
		return;
	}

	FScopeEnter Entry = ScopeStack.Pop();

	if (Provider->NumCpuEvents)
	{
		++(*Provider->NumCpuEvents);
	}

	if (Provider->Options && Provider->Options->bSummaryOnly)
	{
		return;
	}

	double Duration = EndTime - Entry.StartTime;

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

	// Resolve timer name  --  use the main timer ID for metadata entries
	uint32 ResolvedTimerId = Entry.TimerId;
	if (int32(Entry.TimerId) < 0)
	{
		uint32 MetaIdx = ~Entry.TimerId;
		if (MetaIdx < uint32(Provider->Metadatas.Num()))
		{
			ResolvedTimerId = Provider->Metadatas[MetaIdx].TimerId;
		}
	}

	// Apply timer name filter
	if (Provider->Options && !Provider->Options->TimerFilter.IsEmpty())
	{
		const FString* TimerName = Provider->LookupTimerName(Entry.TimerId);
		if (!TimerName || !TimerName->Contains(Provider->Options->TimerFilter))
		{
			return;
		}
	}

	// CSV frame number extraction (CsvFrames logger mode).
	// When bWantCsvFrameNumbers is set, only "Frame" scopes with breadcrumb metadata are
	// captured.  All other scopes are dropped  --  we don't need full scope group output here.
	if (Provider->Options && Provider->Options->bWantCsvFrameNumbers)
	{
		if (int32(Entry.TimerId) < 0)
		{
			const FString* TimerName = Provider->LookupTimerName(Entry.TimerId);
			if (TimerName && *TimerName == TEXT("Frame") && Provider->CsvFrameNumbers)
			{
				uint32 MetaIdx = ~Entry.TimerId;
				if (MetaIdx < uint32(Provider->Metadatas.Num()))
				{
					const TArray<uint8>& Payload = Provider->Metadatas[MetaIdx].Payload;
					// The RHI Frame breadcrumb payload is two sequential CBOR uints:
					//   Field 0: "Frame Number"      (CurrentFrameCounter)
					//   Field 1: "Csv Frame Number"  (FCsvProfiler::GetCaptureFrameNumberRT())
					// Skip the first value, then read the second.
					int32 ReadOffset = 0;
					uint64 CsvFrameNum = 0;
					if (TraceQueryLocal::SkipCborPrimitive(Payload.GetData(), Payload.Num(), ReadOffset) &&
						TraceQueryLocal::DecodeCborUint(Payload.GetData(), Payload.Num(), ReadOffset, CsvFrameNum))
					{
						Provider->CsvFrameNumbers->Add({ Entry.StartTime, (int64)CsvFrameNum });
					}
				}
			}
		}
		return;  // In CsvFrames mode, never add to ScopeGroups
	}

	if (Provider->ScopeGroups)
	{
		FScopeGroupKey Key;
		Key.ThreadId = ThreadId;
		Key.SpecId = ResolvedTimerId;

		// Resolve parent from the scope stack (after pop, top is the parent)
		uint32 ParentSpecId = 0;
		if (!ScopeStack.IsEmpty())
		{
			uint32 ParentTimerId = ScopeStack.Last().TimerId;
			if (int32(ParentTimerId) < 0)
			{
				uint32 MetaIdx = ~ParentTimerId;
				if (MetaIdx < uint32(Provider->Metadatas.Num()))
				{
					ParentSpecId = Provider->Metadatas[MetaIdx].TimerId;
				}
			}
			else
			{
				ParentSpecId = ParentTimerId;
			}
		}

		// This event's duration should contribute to the parent ScopeStack's ChildInclusiveTime
		if (!ScopeStack.IsEmpty())
		{
			FScopeEnter& ParentScopeEnter = ScopeStack.Top();
			ParentScopeEnter.ChildInclusiveTime += Duration;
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

		// Pass the new data point through to the Analyzer
		if (Provider->ScopeDataPointCallback.IsSet())
		{
			Provider->ScopeDataPointCallback(Point);
		}
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// FTraceQueryCounter + FTraceQueryCounterProvider
////////////////////////////////////////////////////////////////////////////////////////////////////

void FTraceQueryCounter::SetValue(double Time, int64 Value)
{
	if (NumCounterValues)
	{
		++(*NumCounterValues);
	}

	if (!Options || Options->bSummaryOnly)
	{
		return;
	}

	if (TimeFilterCallback && !TimeFilterCallback(Time))
	{
		return;
	}

	if (Options && !Options->CounterFilter.IsEmpty() && !Name.Contains(Options->CounterFilter))
	{
		return;
	}

	if (TraceCounterCallback)
	{
		FTraceCounterValue CounterValue;
		CounterValue.Time = Time;
		CounterValue.CounterId = CounterId;
		CounterValue.Name = Name;
		CounterValue.ValueType = ETraceCounterValueType::Type_Int64;
		CounterValue.Int64Value = Value;

		TraceCounterCallback(CounterValue);
	}
}

void FTraceQueryCounter::SetValue(double Time, double Value)
{
	if (NumCounterValues)
	{
		++(*NumCounterValues);
	}

	if (!Options || Options->bSummaryOnly)
	{
		return;
	}

	if (TimeFilterCallback && !TimeFilterCallback(Time))
	{
		return;
	}

	if (Options && !Options->CounterFilter.IsEmpty() && !Name.Contains(Options->CounterFilter))
	{
		return;
	}

	if (TraceCounterCallback)
	{
		FTraceCounterValue CounterValue;
		CounterValue.Time = Time;
		CounterValue.CounterId = CounterId;
		CounterValue.Name = Name;
		CounterValue.ValueType = ETraceCounterValueType::Type_Double;
		CounterValue.DoubleValue = Value;

		TraceCounterCallback(CounterValue);
	}
}

TraceServices::IEditableCounter* FTraceQueryCounterProvider::CreateEditableCounter()
{
	auto Counter = MakeUnique<FTraceQueryCounter>();
	Counter->Options = Options;
	Counter->TraceCounterCallback = TraceCounterCallback;
	Counter->TimeFilterCallback = TimeFilterCallback;
	Counter->NumCounterValues = NumCounterValues;
	Counter->CounterId = NextCounterId++;

	if (NumCounterSpecs)
	{
		++(*NumCounterSpecs);
	}

	FTraceQueryCounter* Ptr = Counter.Get();
	Counters.Add(MoveTemp(Counter));
	return Ptr;
}
