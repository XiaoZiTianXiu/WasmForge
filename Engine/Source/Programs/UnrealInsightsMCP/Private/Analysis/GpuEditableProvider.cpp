// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GpuEditableProvider.h"

#include "StreamRecords.h"
#include "Math/UnrealMathUtility.h"
#include "TraceServices/Model/AnalysisSession.h"

namespace TraceAnalysisCore
{

FGpuEditableProvider::FGpuEditableProvider(TraceServices::IAnalysisSession& InSession, FGpuData& InGpuData)
	: Session(InSession)
	, GpuData(InGpuData)
{
	Timers.AddDefaulted();
}

void FGpuEditableProvider::Finalize()
{
	// AddGpuQueue creates a queue with its work and breadcrumb timelines, so FindQueue never returns nullptr here
	for (TPair<uint32, TUniquePtr<FWorkTimeline>>& Pair : WorkTimelines)
	{
		FWorkTimeline& Timeline = *Pair.Value;
		Timeline.CloseOpenScopes();
		GpuData.EarliestStartTime = FMath::Min(GpuData.EarliestStartTime, Timeline.EarliestStartTime);
		GpuData.LatestEndTime = FMath::Max(GpuData.LatestEndTime, Timeline.LatestEndTime);
		GpuData.NumWorkIntervals += Timeline.NumWorkIntervals;
		GpuData.NumWaitIntervals += Timeline.NumWaitIntervals;
		GpuData.NumWorkEvents += Timeline.NumEvents;
		GpuData.NumFrameZeroIntervals += Timeline.NumFrameZeroIntervals;
		GpuData.WorkIntervals.Add(Pair.Key, MoveTemp(Timeline.Intervals));
		FindQueue(Pair.Key)->Errors.Add(Timeline.Errors);
	}

	for (const TPair<uint32, TUniquePtr<FBreadcrumbTimeline>>& Pair : BreadcrumbTimelines)
	{
		FGpuDataErrors& Errors = FindQueue(Pair.Key)->Errors;
		for (const TPair<uint32, uint64>& Count : Pair.Value->CountsByTimerId)
		{
			GpuData.NumBreadcrumbs += Count.Value;
			const TCHAR* Name = Count.Key < uint32(Timers.Num()) ? Timers[Count.Key].Name : nullptr;
			// The analyzer names a timer "<unknown>" until its breadcrumb spec arrives.
			if (!Name || !*Name || FCString::Strcmp(Name, TEXT("<unknown>")) == 0)
			{
				Errors.NumUnnamedBreadcrumbs += Count.Value;
			}
			else if (FCString::Strcmp(Name, TEXT("MaterialDrawEvent")) == 0)
			{
				GpuData.NumDrawEventScopes += Count.Value;
			}
			// RDG names this timer only for the scope with the pass name that it adds around each pass when pass names
			// are on. Other RDG scopes are timers with their own names, which the trace cannot tell from other breadcrumbs.
			else if (FCString::Strcmp(Name, TEXT("RDGEvent")) == 0)
			{
				GpuData.NumRdgPassNameScopes += Count.Value;
			}
		}
	}

	for (const TPair<uint32, uint64>& Pair : NumEventsWithNoQueueSpec)
	{
		if (FGpuQueueInfo* Queue = FindQueue(Pair.Key))
		{
			Queue->Errors.NumEventsBeforeQueueSpec += Pair.Value;
		}
		else
		{
			GpuData.NumEventsByUndeclaredQueue.Add(Pair.Key, Pair.Value);
		}
	}

	for (const FGpuQueueInfo& Queue : GpuData.Queues)
	{
		GpuData.Errors.Add(Queue.Errors);
	}

	GpuData.BuildFrames();

	WorkTimelines.Empty();
	BreadcrumbTimelines.Empty();
	Metadatas.Empty();
	NumEventsWithNoQueueSpec.Empty();
}

uint32 FGpuEditableProvider::AddTimer(TraceServices::ETimingProfilerTimerType Type)
{
	if (Type == TraceServices::ETimingProfilerTimerType::GpuScope)
	{
		TraceServices::FTimingProfilerTimer& Timer = Timers.AddDefaulted_GetRef();
		Timer.Id = uint32(Timers.Num() - 1);
		Timer.Type = Type;
		return Timer.Id;
	}
	return 0;
}

void FGpuEditableProvider::SetTimerName(uint32 TimerId, FStringView Name)
{
	check(TimerId > 0 && TimerId < uint32(Timers.Num()));
	Timers[TimerId].Name = Session.StoreString(Name);
}

FGpuQueueInfo* FGpuEditableProvider::FindQueue(uint32 QueueId)
{
	return GpuData.Queues.FindByPredicate([QueueId](const FGpuQueueInfo& Queue) { return Queue.QueueId == QueueId; });
}

bool FGpuEditableProvider::IsGpuWaitTimer(uint32 TimerId) const
{
	const TCHAR* Name = TimerId < uint32(Timers.Num()) ? Timers[TimerId].Name : nullptr;
	return Name && FCString::Strcmp(Name, TEXT("GpuWait")) == 0;
}

void FGpuEditableProvider::SetMetadataSpec(uint32 TimerId, uint32 MetadataSpecId)
{
	check(TimerId > 0 && TimerId < uint32(Timers.Num()));
	Timers[TimerId].MetadataSpecId = MetadataSpecId;
}

uint32 FGpuEditableProvider::AddMetadataSpec(TraceServices::FMetadataSpec&& Spec)
{
	// A spec with the same Format and field name pointers gets the existing id.
	uint32 Hash = PointerHash(Spec.Format);
	for (const TCHAR* Field : Spec.FieldNames)
	{
		Hash ^= PointerHash(Field);
	}

	TArray<uint32> FoundMetadataSpecIds;
	MetadataSpecMap.MultiFind(Hash, FoundMetadataSpecIds);
	for (uint32 FoundMetadataSpecId : FoundMetadataSpecIds)
	{
		const TraceServices::FMetadataSpec& FoundSpec = MetadataSpecs[FoundMetadataSpecId];
		// Pointer compare: the analyzer passes strings from Session.StoreString, so equal text has an equal pointer.
		if (FoundSpec.Format == Spec.Format && FoundSpec.FieldNames == Spec.FieldNames)
		{
			return FoundMetadataSpecId;
		}
	}

	const uint32 MetadataSpecId = uint32(MetadataSpecs.Num());
	MetadataSpecs.Add(MoveTemp(Spec));
	MetadataSpecMap.Add(Hash, MetadataSpecId);
	return MetadataSpecId;
}

const TraceServices::FMetadataSpec* FGpuEditableProvider::GetMetadataSpec(uint32 MetadataSpecId) const
{
	return MetadataSpecId < uint32(MetadataSpecs.Num()) ? &MetadataSpecs[MetadataSpecId] : nullptr;
}

uint32 FGpuEditableProvider::AddMetadata(uint32 MainTimerId, TArray<uint8>&& Metadata)
{
	// Every metadata gets an entry, so the analyzer and the timelines can resolve the timer id.
	// The timer is not known to be GpuWork / GpuWait here (timer names can be shared by breadcrumbs), so the
	// frame is decoded from any {"Frame": N} payload; only the work timeline reads it.
	// TODO: Add the breadcrumb payload (pass and draw names)
	FMetadataEntry& Entry = Metadatas.AddDefaulted_GetRef();
	Entry.TimerId = MainTimerId;
	uint64 Frame = 0;
	if (FindCborMapUint(Metadata.GetData(), Metadata.Num(), "Frame", Frame))
	{
		Entry.Frame = uint32(Frame);
	}
	return ~uint32(Metadatas.Num() - 1);
}

uint32 FGpuEditableProvider::GetOriginalTimerIdFromMetadata(uint32 MetadataTimerId) const
{
	// A timer id is returned as is; a metadata id out of range gives 0.
	if (int32(MetadataTimerId) >= 0)
	{
		return MetadataTimerId;
	}
	MetadataTimerId = ~MetadataTimerId;
	return MetadataTimerId < uint32(Metadatas.Num()) ? Metadatas[MetadataTimerId].TimerId : 0;
}

uint32 FGpuEditableProvider::GetTimerCount() const
{
	return uint32(Timers.Num());
}

const TraceServices::FTimingProfilerTimer* FGpuEditableProvider::GetTimer(uint32 TimerId) const
{
	TimerId = GetOriginalTimerIdFromMetadata(TimerId);
	return TimerId < uint32(Timers.Num()) ? &Timers[TimerId] : nullptr;
}

TArrayView<uint8> FGpuEditableProvider::GetEditableMetadata(uint32 MetadataTimerId)
{
	// Not called by the GPU analyzer.
	return TArrayView<uint8>();
}

void FGpuEditableProvider::AddGpuQueue(uint32 QueueId, uint8 GPU, uint8 Index, uint8 Type, const TCHAR* Name)
{
	// A queue declared again is ignored. Only the name can differ:
	// GPU, index and type are bits of the queue id.
	if (WorkTimelines.Contains(QueueId))
	{
		FGpuQueueInfo* Queue = FindQueue(QueueId);
		if (!Queue->Name.Equals(Name, ESearchCase::CaseSensitive))
		{
			++Queue->Errors.NumRedeclarations;
		}
		return;
	}

	WorkTimelines.Add(QueueId, MakeUnique<FWorkTimeline>(this));
	BreadcrumbTimelines.Add(QueueId, MakeUnique<FBreadcrumbTimeline>(this));

	FGpuQueueInfo& Queue = GpuData.Queues.AddDefaulted_GetRef();
	Queue.QueueId = QueueId;
	Queue.Gpu = GPU;
	Queue.Index = Index;
	Queue.Type = Type;
	Queue.Name = Name;
}

TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>* FGpuEditableProvider::GetGpuQueueEditableTimeline(uint32 QueueId)
{
	const TUniquePtr<FBreadcrumbTimeline>* Timeline = BreadcrumbTimelines.Find(QueueId);
	if (!Timeline)
	{
		++NumEventsWithNoQueueSpec.FindOrAdd(QueueId);
		return nullptr;
	}
	return Timeline->Get();
}

TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>* FGpuEditableProvider::GetGpuQueueWorkEditableTimeline(uint32 QueueId)
{
	const TUniquePtr<FWorkTimeline>* Timeline = WorkTimelines.Find(QueueId);
	if (!Timeline)
	{
		++NumEventsWithNoQueueSpec.FindOrAdd(QueueId);
		return nullptr;
	}
	return Timeline->Get();
}

TraceServices::IEditableTimeline<TraceServices::FTimingProfilerEvent>& FGpuEditableProvider::GetCpuThreadEditableTimeline(uint32 ThreadId)
{
	// Pure virtual on the interface; the GPU analyzer never calls it.
	checkNoEntry();
	static FBreadcrumbTimeline Unused(nullptr);
	return Unused;
}

void FGpuEditableProvider::FWorkTimeline::AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event)
{
	++NumEvents;
	if (!OpenScopes.IsEmpty())
	{
		++Errors.NumNestedBegins;
	}
	OpenScopes.Push({ StartTime, Event.TimerIndex });
	LastTime = StartTime;
}

void FGpuEditableProvider::FWorkTimeline::AppendEndEvent(double EndTime)
{
	++NumEvents;
	EndScope(EndTime);
}

void FGpuEditableProvider::FWorkTimeline::EndScope(double EndTime)
{
	LastTime = EndTime;
	// The analyzer ends only the scopes on its own work stack, so this means the queue had no timeline when
	// the scope began (queue declared after its first work).
	if (OpenScopes.IsEmpty())
	{
		++Errors.NumEndsWithNoOpenScope;
		return;
	}

	const FOpenScope Scope = OpenScopes.Pop(EAllowShrinking::No);

	// GpuWork and GpuWait scopes always carry metadata, so their timer index is a ~MetadataIndex.
	const uint32 MetadataIndex = ~Scope.TimerIndex;
	if (MetadataIndex >= uint32(Provider->Metadatas.Num()))
	{
		++Errors.NumScopesWithNoMetadata;
		return;
	}

	// Only GpuWork and GpuWait scopes are on this timeline. A scope whose frame was not decoded is dropped.
	const FMetadataEntry& Entry = Provider->Metadatas[MetadataIndex];
	if (Entry.Frame == NoFrame)
	{
		++Errors.NumFrameDecodeFailures;
		return;
	}
	// Frame 0 is dropped: the first two frames together, or the end of a frame already running (late or cut trace)
	if (Entry.Frame == 0)
	{
		++NumFrameZeroIntervals;
		return;
	}

	FGpuWorkInterval& Interval = Intervals.AddDefaulted_GetRef();
	Interval.StartTime = Scope.StartTime;
	Interval.EndTime = EndTime;
	Interval.Frame = Entry.Frame;
	Interval.bIsWait = Provider->IsGpuWaitTimer(Entry.TimerId);
	NumWorkIntervals += Interval.bIsWait ? 0 : 1;
	NumWaitIntervals += Interval.bIsWait ? 1 : 0;
	EarliestStartTime = FMath::Min(EarliestStartTime, Interval.StartTime);
	LatestEndTime = FMath::Max(LatestEndTime, Interval.EndTime);
}

void FGpuEditableProvider::FWorkTimeline::CloseOpenScopes()
{
	Errors.NumOpenAtEnd += uint32(OpenScopes.Num());
	while (!OpenScopes.IsEmpty())
	{
		EndScope(LastTime);
	}
}

void FGpuEditableProvider::FBreadcrumbTimeline::AppendBeginEvent(double StartTime, const TraceServices::FTimingProfilerEvent& Event)
{
	// A breadcrumb with metadata has a ~MetadataIndex as timer index: count it by its timer id.
	++CountsByTimerId.FindOrAdd(Provider->GetOriginalTimerIdFromMetadata(Event.TimerIndex));
	LastTime = StartTime;
}

void FGpuEditableProvider::FBreadcrumbTimeline::AppendEndEvent(double EndTime)
{
	LastTime = EndTime;
}

} // namespace TraceAnalysisCore
