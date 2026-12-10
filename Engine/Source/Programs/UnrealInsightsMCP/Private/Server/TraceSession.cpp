// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceSession.h"
#include "InsightsAnalyzer.h"
#include "CpuEditableProvider.h"
#include "CounterProvider.h"
#include "GpuEditableProvider.h"
#include "InsightsLogAnalyzer.h"
#include "RegionAnalyzer.h"
#include "Aggregation.h"
#include "UnrealInsightsMCP.h"

#include "Algo/BinarySearch.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/UnrealMemory.h"
#include "Math/NumericLimits.h"
#include "Tasks/Task.h"
#include "Templates/UnrealTemplate.h"

#include "Trace/Analysis.h"
#include "Trace/Analyzer.h"
#include "Trace/DataStream.h"

#include "TraceServices/AnalyzerFactories.h"

#include "TraceServices/ITraceServicesModule.h"
#include "TraceServices/AnalysisService.h"
#include "TraceServices/ModuleService.h"
#include "Modules/ModuleManager.h"

#include "TraceServices/Model/AllocationsProvider.h"
#include "TraceServices/Model/Callstack.h"
#include "TraceServices/Model/MetadataProvider.h"
#include "TraceServices/Model/Definitions.h"
#include "TraceServices/Model/Strings.h"

#include "TraceServices/Model/LoadTimeProfiler.h"
#include "TraceServices/Containers/Tables.h"

#include "TraceServices/Model/AnalysisSession.h"
#include "TraceServices/Model/NetProfiler.h"
#include "TraceServices/Model/TimingProfiler.h"
#include "TraceServices/Model/ObjectProvider.h"

// HasAllocationEvents() asserts when called outside a read scope of the provider.
static bool HasAllocationEvents(const TraceServices::IAllocationsProvider& Provider)
{
	TraceServices::FProviderReadScopeLock ProviderReadScope(Provider);
	return Provider.HasAllocationEvents();
}

namespace
{
	// Pass-1 analyzer that tells whether the trace holds any event: it leaves the analysis at the first one, so it costs
	// nothing more. A trace cut short inside its first event has a header and no event. It reads the "$Trace" events
	// only, as every trace starts with one ($Trace.NewTrace): the engine keeps a retired analyzer's routes, so a route to
	// every event would make each later event of a kind no other analyzer reads go through them.
	struct FTraceEventProbe : public UE::Trace::IAnalyzer
	{
		bool bHasEvent = false;

		virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override
		{
			Context.InterfaceBuilder.RouteLoggerEvents(0, "$Trace");
		}

		virtual bool OnEvent(uint16 /*RouteId*/, EStyle /*Style*/, const FOnEventContext& /*Context*/) override
		{
			bHasEvent = true;
			return false;
		}
	};

	// Pass-1 analyzer that only counts VerseVM sampling events (both logger names the official
	// FVerseAnalyzer routes), so a trace opened without include_verse can still say it has Verse data.
	// Decoding is left to the official pass: counting costs one routed callback per sample.
	struct FVerseSampleCounter : public UE::Trace::IAnalyzer
	{
		uint64 SampleCount = 0;

		virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override
		{
			FInterfaceBuilder& Builder = Context.InterfaceBuilder;
			Builder.RouteEvent(0, "Verse", "BytecodeSample");
			Builder.RouteEvent(0, "Verse", "NativeSample");
			Builder.RouteEvent(0, "VerseVMSampler", "SampleEvent");
			Builder.RouteEvent(0, "VerseVMSampler", "NativeSampleEvent");
		}

		virtual bool OnEvent(uint16 /*RouteId*/, EStyle /*Style*/, const FOnEventContext& /*Context*/) override
		{
			++SampleCount;
			return true;
		}
	};
}

FString FInsightsTraceSession::LoadTrace(const FString& FilePath, bool bIncludeMemory, bool bIncludeAssetLoading, bool bIncludeNet, bool bIncludeCsvFrames, bool bIncludeObjects, bool bIncludeVerse, bool bIncludeGpu)
{
	bMemoryModeEnabled = bIncludeMemory;
	bAssetLoadingModeEnabled = bIncludeAssetLoading;
	bNetModeEnabled = bIncludeNet;
	bCsvFramesModeEnabled = bIncludeCsvFrames;
	bObjectsModeEnabled = bIncludeObjects;
	bVerseModeEnabled = bIncludeVerse;
	bGpuModeEnabled = bIncludeGpu;
	AnalysisMessages.Reset();

	// The time of the last timestamped event, from the analysis sessions of both passes.
	double SessionDurationSeconds = 0.0;

	// Pass 1 (always): custom analyzers populate our own structures; every non-memory tool reads them.
	{
		UE::Trace::FFileDataStream DataStream;
		if (!DataStream.Open(*FilePath))
		{
			return FString::Printf(TEXT("Failed to open trace file: %s"), *FilePath);
		}

		UE::Trace::FAnalysisContext AnalysisContext;

		FInsightsAnalyzer InsightsAnalyzer(SessionMetadata, FrameData, CounterInfoMap, CounterSamples);
		AnalysisContext.AddAnalyzer(InsightsAnalyzer);

		TSharedPtr<TraceServices::IAnalysisSession> LocalAnalysisSession =
			TraceServices::CreateAnalysisSession(0, nullptr, TUniquePtr<UE::Trace::IInDataStream>(nullptr));

		TraceAnalysisCore::FCpuEditableProvider CpuProvider(TraceAnalysisCore::ERetentionPolicy::RetainInSession);
		CpuProvider.TimerInfoMap = &TimerInfoMap;
		CpuProvider.ScopeEvents = &ScopeEvents;

		// Not interned in LocalAnalysisSession, so the sequence outlives it with no copy step.
		if (bIncludeCsvFrames)
		{
			CpuProvider.CsvFrameNumbers = &CsvFrameNumbers;
		}
		TSharedPtr<UE::Trace::IAnalyzer> CpuAnalyzer =
			TraceServices::CreateCpuProfilerAnalyzer(*LocalAnalysisSession, CpuProvider, CpuProvider);
		AnalysisContext.AddAnalyzer(*CpuAnalyzer);

		TSharedPtr<UE::Trace::IAnalyzer> CsvAnalyzer =
			TraceServices::CreateCsvProfilerMinTraceAnalyzer(*LocalAnalysisSession, CpuProvider, CpuProvider);
		AnalysisContext.AddAnalyzer(*CsvAnalyzer);

		TraceAnalysisCore::FCounterProvider CounterProvider(TraceAnalysisCore::ERetentionPolicy::RetainInSession);
		CounterProvider.CounterInfoMap = &CounterInfoMap;
		CounterProvider.CounterSamples = &CounterSamples;
		TSharedPtr<UE::Trace::IAnalyzer> CounterAnalyzer =
			TraceServices::CreateCountersAnalyzer(*LocalAnalysisSession, CounterProvider);
		AnalysisContext.AddAnalyzer(*CounterAnalyzer);

		// Opt-in: the GPU analyzer also writes the per-queue draw and primitive counters, so they exist only in this mode.
		TUniquePtr<TraceAnalysisCore::FGpuEditableProvider> GpuProvider;
		TSharedPtr<UE::Trace::IAnalyzer> GpuAnalyzer;
		if (bIncludeGpu)
		{
			GpuProvider = MakeUnique<TraceAnalysisCore::FGpuEditableProvider>(*LocalAnalysisSession, GpuData);
			GpuAnalyzer = TraceServices::CreateGpuProfilerAnalyzer(*LocalAnalysisSession, *GpuProvider, CounterProvider);
			AnalysisContext.AddAnalyzer(*GpuAnalyzer);
		}

		FInsightsLogAnalyzer LogAnalyzer(LogMessages);
		AnalysisContext.AddAnalyzer(LogAnalyzer);

		// Always on rather than opt-in: region routing is 4 Misc events, so the cost is negligible.
		TraceServices::FRegionProvider RegionProvider(*LocalAnalysisSession);
		FRegionAnalyzer RegionAnalyzer(*LocalAnalysisSession, RegionProvider);
		AnalysisContext.AddAnalyzer(RegionAnalyzer);

		// Always on: counts Verse samples so trace_open / trace_overview can flag them.
		FVerseSampleCounter VerseCounter;
		AnalysisContext.AddAnalyzer(VerseCounter);

		FTraceEventProbe EventProbe;
		AnalysisContext.AddAnalyzer(EventProbe);

		// The analysis engine reports a corrupt or unsupported stream only through this delegate, on the analysis thread;
		// the messages are read once Wait has returned. Warnings too, as Insights shows them: the engine stops at some
		// (an event of an unknown uid), and warns of data it could not read at the end of the analysis.
		AnalysisContext.SetMessageDelegate(UE::Trace::FMessageDelegate::CreateLambda(
			[this](UE::Trace::EAnalysisMessageSeverity Severity, FStringView Message)
			{
				// The first few, each once: a corrupt trace can report one per damaged event.
				if (Severity == UE::Trace::EAnalysisMessageSeverity::Info || AnalysisMessages.Num() >= 8)
				{
					return;
				}
				FString Text(Message);
				if (!AnalysisMessages.ContainsByPredicate(
						[&Text](const FAnalysisMessage& Known) { return Known.Text.Equals(Text, ESearchCase::CaseSensitive); }))
				{
					AnalysisMessages.Add({ MoveTemp(Text), Severity == UE::Trace::EAnalysisMessageSeverity::Error });
				}
			}));

		UE_LOGF(LogInsightsMCP, Log, "Processing trace file (timing/counters/logs/frames): %ls", *FilePath);
		AnalysisContext.Process(DataStream).Wait();
		VerseSamplesInTrace = VerseCounter.SampleCount;
		for (const FAnalysisMessage& AnalysisMessage : AnalysisMessages)
		{
			UE_LOGF(LogInsightsMCP, Warning, "Trace analysis %ls in %ls: %ls",
				AnalysisMessage.bIsError ? TEXT("error") : TEXT("warning"), *FilePath, *AnalysisMessage.Text);
		}
		if (!EventProbe.bHasEvent)
		{
			// The first error says most; a warning, if there is no error.
			const FAnalysisMessage* Reason = AnalysisMessages.FindByPredicate(
				[](const FAnalysisMessage& AnalysisMessage) { return AnalysisMessage.bIsError; });
			if (!Reason && !AnalysisMessages.IsEmpty())
			{
				Reason = &AnalysisMessages[0];
			}
			return FString::Printf(TEXT("The trace holds no event (%s): %s"),
				Reason ? *Reason->Text : TEXT("it ends before its first event is complete"), *FilePath);
		}

		// Scopes with metadata were retained under their raw ~MetadataId; resolve them now that every
		// metadata event has been analyzed.
		CpuProvider.ResolveRetainedMetadataTimerIds();

		if (GpuProvider)
		{
			GpuProvider->Finalize();
		}

		{
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*LocalAnalysisSession);
			SessionDurationSeconds = LocalAnalysisSession->GetDurationSeconds();
		}

		// Copy out before LocalAnalysisSession, which interns the region name strings, goes out of
		// scope. Enumeration order and the open-region -1.0 mapping must match the CLI's.
		{
			RegionProvider.BeginRead();
			const TraceServices::IRegionTimeline& Timeline = RegionProvider.GetDefaultTimeline();
			Timeline.EnumerateLanes([this](const TraceServices::FRegionLane& Lane, const int32 /*Depth*/)
			{
				Lane.EnumerateRegions(0.0, TNumericLimits<double>::Max(),
					[this](const TraceServices::FTimeRegion& Region) -> bool
				{
					const TCHAR* Name = Region.Timer ? Region.Timer->Name : nullptr;
					if (!Name || !*Name)
					{
						return true;
					}

					const bool bOpen = !FMath::IsFinite(Region.EndTime) || Region.EndTime >= 1e29;

					FRegionRecord& Record = Regions.AddDefaulted_GetRef();
					Record.Name = Name;
					Record.BeginTime = Region.BeginTime;
					Record.EndTime = bOpen ? -1.0 : Region.EndTime;
					return true;
				});
			});
			RegionProvider.EndRead();
		}
	}

	// Pass 2 (memory and/or asset-loading mode): the official TraceServices analysis
	// service runs the requested analyzer modules. We keep the resulting session and the
	// memory/asset-loading tools query it directly via the public Read*Provider() helpers.
	// Public API only -- no private analyzer headers. A single Analyze() covers both
	// modules, so both providers read from one official session.
	//
	// Symbol resolution (FSymslibResolver: pdb + dwarf, cross-platform) needs GConfig and
	// the task graph, both initialized in main (see UnrealInsightsMCP.cpp).
	if (bIncludeMemory || bIncludeAssetLoading || bIncludeNet || bIncludeObjects || bIncludeVerse)
	{
		ITraceServicesModule& TraceServicesModule =
			FModuleManager::LoadModuleChecked<ITraceServicesModule>("TraceServices");

		TSharedPtr<TraceServices::IModuleService> ModuleService = TraceServicesModule.GetModuleService();
		// SetModuleEnabled is additive per module. Enable exactly the modules requested:
		// MemoryModule registers Allocations/Callstacks/Module/Metadata; LoadTimeProfiler
		// registers the async-loading Requests/Packages/Exports providers; NetProfilerModule
		// registers the NetTrace analyzer + NetProfiler provider. Passing the flag directly
		// disables unrequested modules (memory analysis is expensive -- skip it for, e.g., a
		// net-only open). The TimingProfiler module, whose FVerseAnalyzer fills the Verse timeline
		// the trace-verse tools read, is enabled by default (IModule::ShouldBeEnabledByDefault) and
		// is left alone: it already runs in every official pass, and pass 1 covers CPU timing for
		// the modes that never reach this point.
		ModuleService->SetModuleEnabled(FName("TraceModule_Memory"), bIncludeMemory);
		ModuleService->SetModuleEnabled(FName("TraceModule_LoadTimeProfiler"), bIncludeAssetLoading);
		ModuleService->SetModuleEnabled(FName("TraceModule_NetProfiler"), bIncludeNet);
		ModuleService->SetModuleEnabled(FName("TraceModule_Object"), bIncludeObjects);

		TSharedPtr<TraceServices::IAnalysisService> AnalysisService = TraceServicesModule.GetAnalysisService();

		UE_LOGF(LogInsightsMCP, Log, "Processing trace file (official analysis pass; memory=%d asset_loading=%d net=%d verse=%d): %ls",
			bIncludeMemory ? 1 : 0, bIncludeAssetLoading ? 1 : 0, bIncludeNet ? 1 : 0, bIncludeVerse ? 1 : 0, *FilePath);
		TSharedPtr<const TraceServices::IAnalysisSession> Session = AnalysisService->Analyze(*FilePath);

		if (!Session.IsValid())
		{
			return FString::Printf(TEXT("Failed to run official analysis pass on trace file: %s"), *FilePath);
		}

		AnalysisSession = Session;

		// The official pass runs every default analyzer, so it can see events that pass 1 skips.
		{
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
			SessionDurationSeconds = FMath::Max(SessionDurationSeconds, AnalysisSession->GetDurationSeconds());
		}

		if (bIncludeMemory)
		{
			const TraceServices::IAllocationsProvider* AllocProvider =
				TraceServices::ReadAllocationsProvider(*AnalysisSession);
			bHasMemoryData = (AllocProvider != nullptr) && HasAllocationEvents(*AllocProvider);
		}

		if (bIncludeAssetLoading)
		{
			// The provider is non-null whenever the LoadTimeProfiler module ran, even for a
			// trace captured without the loadtime channel. GetTimelineCount() > 0 confirms the
			// trace actually carried asset-load events (mirrors the memory path's
			// HasAllocationEvents() check).
			const TraceServices::ILoadTimeProfilerProvider* LoadTimeProvider =
				TraceServices::ReadLoadTimeProfilerProvider(*AnalysisSession);
			bHasAssetLoadingData = (LoadTimeProvider != nullptr) && (LoadTimeProvider->GetTimelineCount() > 0);
		}

		if (bIncludeObjects)
		{
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
			if (const TraceServices::IObjectProvider* ObjectProvider =
					TraceServices::ReadObjectProvider(*AnalysisSession))
			{
				ObjectProvider->BeginRead();

				TMap<FString, FObjectClassAggregate> ClassAggregates;

				ObjectOverview.SnapshotCount = ObjectProvider->GetNumSnapshots();
				ObjectProvider->EnumerateSnapshots([this, ObjectProvider, &ClassAggregates](const TraceServices::IObjectSnapshot& Snapshot)
				{
					ObjectOverview.ObjectCount += Snapshot.GetObjectCount();
					ObjectOverview.ReferenceCount += Snapshot.GetNumReferences();
					ObjectOverview.TracedObjectArrayNum = Snapshot.GetTracedObjectArrayNum();
					ObjectOverview.bHasTotalMemorySizes |= Snapshot.HasTotalMemorySizes();
					ObjectOverview.SnapshotTime = Snapshot.GetStartTime();

					TMap<uint32, FString> ClassNames;
					for (const TraceServices::FObjectInfo& Object : Snapshot.GetObjectsArray())
					{
						if (Object.Id == uint32(-1))
						{
							continue;
						}

						ObjectOverview.TotalSystemMemoryBytes += Object.SystemMemoryBytes;
						ObjectOverview.TotalVideoMemoryBytes += Object.VideoMemoryBytes;

						FString* ClassName = ClassNames.Find(Object.ClassId);
						if (!ClassName)
						{
							const TraceServices::FObjectInfo* ClassInfo = (Object.ClassId != uint32(-1))
								? ObjectProvider->GetObject(Snapshot.GetId(), Object.ClassId)
								: nullptr;

							if (ClassInfo && ClassInfo->Name)
							{
								ClassName = &ClassNames.Add(Object.ClassId, ClassInfo->Name);
							}
							else if (Object.ClassId == uint32(-1))
							{
								ClassName = &ClassNames.Add(Object.ClassId, TEXT("<no class recorded>"));
							}
							else
							{
								ClassName = &ClassNames.Add(Object.ClassId, TEXT("<class not in snapshot>"));
							}
						}

						FObjectClassAggregate& Aggregate = ClassAggregates.FindOrAdd(*ClassName);
						if (Aggregate.ClassName.IsEmpty())
						{
							Aggregate.ClassName = *ClassName;
						}
						++Aggregate.InstanceCount;
						Aggregate.SystemMemoryBytes += Object.SystemMemoryBytes;
						Aggregate.VideoMemoryBytes += Object.VideoMemoryBytes;

						if (Object.SystemMemoryBytes > 0 || Object.VideoMemoryBytes > 0)
						{
							FObjectInstance& Instance = ObjectInstances.AddDefaulted_GetRef();
							Instance.Name = Object.Name ? Object.Name : TEXT("");
							Instance.ClassName = Aggregate.ClassName;
							Instance.PackagePath = Object.PackagePath ? Object.PackagePath
								: (Object.SourcePackageName ? Object.SourcePackageName : TEXT(""));
							Instance.SystemMemoryBytes = Object.SystemMemoryBytes;
							Instance.VideoMemoryBytes = Object.VideoMemoryBytes;
						}
					}

					return true;
				});

				ClassAggregates.GenerateValueArray(ObjectClassAggregates);
				ObjectClassAggregates.Sort([](const FObjectClassAggregate& A, const FObjectClassAggregate& B)
				{
					return A.InstanceCount > B.InstanceCount;
				});

				ObjectOverview.ClassCount = ObjectClassAggregates.Num();
				ObjectOverview.bHasObjectData = ObjectOverview.ObjectCount > 0;

				ObjectProvider->EndRead();
			}
		}

		if (bIncludeNet)
		{
			// GetNetTraceVersion() returns 0 when the trace carries no net data.
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
			const TraceServices::INetProfilerProvider* NetProvider =
				TraceServices::ReadNetProfilerProvider(*AnalysisSession);
			bHasNetData = (NetProvider != nullptr) && (NetProvider->GetNetTraceVersion() != 0);
		}

		if (bIncludeVerse)
		{
			// The TimingProfiler provider exists for any trace; only a non-zero sample count
			// confirms the trace carried VerseVM sampling events (server, verse channel).
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
			const TraceServices::ITimingProfilerProvider* TimingProvider =
				TraceServices::ReadTimingProfilerProvider(*AnalysisSession);
			VerseSampleCount = (TimingProvider != nullptr && TimingProvider->HasVerseTiming())
				? TimingProvider->GetVerseSamplePointCount()
				: 0;
		}
	}

	UE_LOGF(LogInsightsMCP, Log, "Trace analysis complete");

	// Give the memory freed during analysis back to the OS.
	FMemory::Trim(/*bTrimThreadCaches*/ true);

	// Derive the frame range from the frame data populated by pass 1 (first and last frame start times,
	// across frame types).
	double MinTime = TNumericLimits<double>::Max();
	double MaxTime = 0.0;
	for (const TPair<uint8, TArray<double>>& Pair : FrameData.FrameStartTimes)
	{
		if (Pair.Value.Num() > 0)
		{
			MinTime = FMath::Min(MinTime, Pair.Value[0]);
			MaxTime = FMath::Max(MaxTime, Pair.Value.Last());
		}
	}
	SessionMetadata.bHasFrames = (MinTime <= MaxTime);
	SessionMetadata.FirstFrameSeconds = SessionMetadata.bHasFrames ? MinTime : 0.0;
	SessionMetadata.LastFrameSeconds = MaxTime;

	// Pass 1's frame analyzer (FInsightsAnalyzer) does not update the session duration, so the last
	// frame bounds it from below.
	SessionMetadata.TraceDurationSeconds = FMath::Max(SessionDurationSeconds, SessionMetadata.LastFrameSeconds);

	LoadedFilePath = FilePath;
	bIsLoaded = true;
	return FString();
}

TArray<FObjectClassAggregate> FInsightsTraceSession::GetObjectClassAggregates(
	int32 TopN,
	const FString& SortBy,
	const FString& NameFilter) const
{
	TArray<FObjectClassAggregate> Results;
	Results.Reserve(ObjectClassAggregates.Num());

	for (const FObjectClassAggregate& Aggregate : ObjectClassAggregates)
	{
		if (!NameFilter.IsEmpty() && !Aggregate.ClassName.Contains(NameFilter))
		{
			continue;
		}

		Results.Add(Aggregate);
	}

	if (SortBy == TEXT("system_bytes"))
	{
		Results.Sort([](const FObjectClassAggregate& A, const FObjectClassAggregate& B)
		{
			return A.SystemMemoryBytes > B.SystemMemoryBytes;
		});
	}
	else if (SortBy == TEXT("video_bytes"))
	{
		Results.Sort([](const FObjectClassAggregate& A, const FObjectClassAggregate& B)
		{
			return A.VideoMemoryBytes > B.VideoMemoryBytes;
		});
	}

	if (TopN > 0 && Results.Num() > TopN)
	{
		Results.SetNum(TopN);
	}

	return Results;
}

TArray<FObjectInstance> FInsightsTraceSession::GetObjectInstances(
	int32 TopN,
	const FString& SortBy,
	const FString& ClassFilter,
	const FString& NameFilter) const
{
	TArray<FObjectInstance> Results;
	Results.Reserve(TopN > 0 && TopN < ObjectInstances.Num() / 4 ? TopN * 4 : ObjectInstances.Num());

	for (const FObjectInstance& Instance : ObjectInstances)
	{
		if (!ClassFilter.IsEmpty() && !Instance.ClassName.Contains(ClassFilter))
		{
			continue;
		}

		if (!NameFilter.IsEmpty() && !Instance.Name.Contains(NameFilter) && !Instance.PackagePath.Contains(NameFilter))
		{
			continue;
		}

		Results.Add(Instance);
	}

	if (SortBy == TEXT("video_bytes"))
	{
		Results.Sort([](const FObjectInstance& A, const FObjectInstance& B)
		{
			return A.VideoMemoryBytes > B.VideoMemoryBytes;
		});
	}
	else
	{
		Results.Sort([](const FObjectInstance& A, const FObjectInstance& B)
		{
			return A.SystemMemoryBytes > B.SystemMemoryBytes;
		});
	}

	if (TopN > 0 && Results.Num() > TopN)
	{
		Results.SetNum(TopN);
	}

	return Results;
}

TArray<FTimerAggregation> FInsightsTraceSession::GetTimerAggregations(
	int32 TopN,
	const FString& SortBy,
	const FString& NameFilter) const
{
	TArray<FTimerAggregation> Results;

	for (const TPair<uint32, TArray<FScopeEvent>>& Pair : ScopeEvents)
	{
		uint32 TimerId = Pair.Key;
		const TArray<FScopeEvent>& Events = Pair.Value;

		if (Events.Num() == 0)
		{
			continue;
		}

		const FTimerInfo* Info = TimerInfoMap.Find(TimerId);
		FString TimerName = Info ? Info->Name : FString::Printf(TEXT("Timer_%u"), TimerId);

		if (!NameFilter.IsEmpty() && !TimerName.Contains(NameFilter))
		{
			continue;
		}

		Results.Add(TraceAnalysisCore::AggregateTimer(TimerId, TimerName, Events));
	}

	if (SortBy == TEXT("total_exclusive"))
	{
		Results.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
		{
			return A.TotalExclusiveTime > B.TotalExclusiveTime;
		});
	}
	else if (SortBy == TEXT("max_inclusive"))
	{
		Results.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
		{
			return A.MaxInclusiveTime > B.MaxInclusiveTime;
		});
	}
	else if (SortBy == TEXT("avg_inclusive"))
	{
		Results.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
		{
			return A.AvgInclusiveTime > B.AvgInclusiveTime;
		});
	}
	else if (SortBy == TEXT("count"))
	{
		Results.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
		{
			return A.Count > B.Count;
		});
	}
	else // default: total_inclusive
	{
		Results.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
		{
			return A.TotalInclusiveTime > B.TotalInclusiveTime;
		});
	}

	if (TopN > 0 && Results.Num() > TopN)
	{
		Results.SetNum(TopN);
	}

	return Results;
}

FFrameStats FInsightsTraceSession::GetFrameStats(uint8 FrameType, double HitchThresholdMs) const
{
	const TArray<double>* StartTimes = FrameData.FrameStartTimes.Find(FrameType);
	if (!StartTimes || StartTimes->Num() < 2)
	{
		return FFrameStats();
	}

	return TraceAnalysisCore::ComputeFrameStats(*StartTimes, HitchThresholdMs);
}

int32 FInsightsTraceSession::GetFrameCount(uint8 FrameType) const
{
	const TArray<double>* StartTimes = FrameData.FrameStartTimes.Find(FrameType);
	return StartTimes ? FMath::Max(StartTimes->Num() - 1, 0) : 0;
}

bool FInsightsTraceSession::GetFrameTimeWindow(
	uint8 FrameType, int32 StartFrame, int32 EndFrame,
	double& OutStartTime, double& OutEndTime) const
{
	const TArray<double>* StartTimes = FrameData.FrameStartTimes.Find(FrameType);
	if (!StartTimes || StartTimes->Num() < 2)
	{
		return false;
	}

	const int32 MaxFrameIndex = StartTimes->Num() - 2;
	if (StartFrame < 0 || EndFrame < StartFrame || EndFrame > MaxFrameIndex)
	{
		return false;
	}

	OutStartTime = (*StartTimes)[StartFrame];
	OutEndTime = (*StartTimes)[EndFrame + 1];
	return true;
}

TArray<FTimerAggregation> FInsightsTraceSession::GetTimerAggregationsInWindow(
	double WindowStart, double WindowEnd, int32 TopN) const
{
	TArray<FTimerAggregation> Results;

	for (const TPair<uint32, TArray<FScopeEvent>>& Pair : ScopeEvents)
	{
		uint32 TimerId = Pair.Key;
		const TArray<FScopeEvent>& Events = Pair.Value;

		if (Events.Num() == 0)
		{
			continue;
		}

		const FTimerInfo* Info = TimerInfoMap.Find(TimerId);
		FString TimerName = Info ? Info->Name : FString::Printf(TEXT("Timer_%u"), TimerId);

		FTimerAggregation Agg = TraceAnalysisCore::AggregateTimerInWindow(TimerId, TimerName, Events, WindowStart, WindowEnd);
		if (Agg.Count > 0)
		{
			Results.Add(MoveTemp(Agg));
		}
	}

	Results.Sort([](const FTimerAggregation& A, const FTimerAggregation& B)
	{
		return A.TotalInclusiveTime > B.TotalInclusiveTime;
	});

	if (TopN > 0 && Results.Num() > TopN)
	{
		Results.SetNum(TopN);
	}

	return Results;
}

bool FInsightsTraceSession::FindTimerIdByName(const FString& TimerName, uint32& OutTimerId) const
{
	for (const TPair<uint32, FTimerInfo>& Pair : TimerInfoMap)
	{
		if (Pair.Value.Name == TimerName)
		{
			OutTimerId = Pair.Key;
			return true;
		}
	}
	return false;
}

FMemoryOverview FInsightsTraceSession::GetMemoryOverview() const
{
	FMemoryOverview Out;
	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		return Out;
	}

	const TraceServices::IAllocationsProvider* Provider =
		TraceServices::ReadAllocationsProvider(*AnalysisSession);
	if (!Provider || !HasAllocationEvents(*Provider))
	{
		return Out;
	}

	Out.bHasMemoryData = true;

	Provider->BeginRead();

	int32 StartIndex = 0, EndIndex = 0;
	Provider->GetTimelineIndexRange(TNumericLimits<double>::Lowest(), TNumericLimits<double>::Max(), StartIndex, EndIndex);

	uint64 AllocSum = 0, FreeSum = 0, MaxBytes = 0;
	uint32 MaxLive = 0;
	double MaxBytesTime = 0.0;

	Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU32::AllocEvents, StartIndex, EndIndex,
		[&](double, double, uint32 Value) { AllocSum += Value; });

	Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU32::FreeEvents, StartIndex, EndIndex,
		[&](double, double, uint32 Value) { FreeSum += Value; });

	Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU64::MaxTotalAllocatedMemory, StartIndex, EndIndex,
		[&](double Time, double, uint64 Value)
		{
			if (Value > MaxBytes)
			{
				MaxBytes = Value;
				MaxBytesTime = Time;
			}
		});

	Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU32::MaxLiveAllocations, StartIndex, EndIndex,
		[&](double, double, uint32 Value)
		{
			if (Value > MaxLive)
			{
				MaxLive = Value;
			}
		});

	Out.AllocEventCount      = AllocSum;
	Out.FreeEventCount       = FreeSum;
	Out.PeakTotalBytes       = MaxBytes;
	Out.PeakTotalBytesTime   = MaxBytesTime;
	Out.PeakLiveAllocations  = MaxLive;

	// Tag count + the set of distinct tag full paths (stored verbatim).
	TSet<FString> TagPathSet;
	int32 TagCount = 0;
	Provider->EnumerateTags([&](const TCHAR* /*ShortName*/, const TCHAR* FullPath, TraceServices::TagIdType /*Id*/, TraceServices::TagIdType /*ParentId*/)
	{
		++TagCount;
		FString FullPathString(FullPath ? FullPath : TEXT(""));
		TagPathSet.Add(MoveTemp(FullPathString));
	});
	Out.TagCount = TagCount;
	Out.TagPaths = TagPathSet.Array();
	Out.TagPaths.Sort();

	Provider->EnumerateRootHeaps([&](HeapId /*Id*/, const TraceServices::IAllocationsProvider::FHeapSpec& Spec)
	{
		Out.RootHeaps.Add(Spec.Name ? FString(Spec.Name) : FString(TEXT("")));
	});

	Provider->EndRead();
	return Out;
}

bool FInsightsTraceSession::GetMemoryTimeline(EMemoryTimelineMetric Metric,
	TArray<double>& OutTimes, TArray<double>& OutValues) const
{
	OutTimes.Reset();
	OutValues.Reset();

	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		return false;
	}

	const TraceServices::IAllocationsProvider* Provider =
		TraceServices::ReadAllocationsProvider(*AnalysisSession);
	if (!Provider)
	{
		return false;
	}

	Provider->BeginRead();

	int32 StartIndex = 0;
	int32 EndIndex = 0;
	Provider->GetTimelineIndexRange(TNumericLimits<double>::Lowest(), TNumericLimits<double>::Max(), StartIndex, EndIndex);

	if (Metric == EMemoryTimelineMetric::MaxTotalBytes)
	{
		Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU64::MaxTotalAllocatedMemory, StartIndex, EndIndex,
			[&](double Time, double, uint64 Value)
			{
				OutTimes.Add(Time);
				OutValues.Add(static_cast<double>(Value));
			});
	}
	else
	{
		Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU32::MaxLiveAllocations, StartIndex, EndIndex,
			[&](double Time, double, uint32 Value)
			{
				OutTimes.Add(Time);
				OutValues.Add(static_cast<double>(Value));
			});
	}

	Provider->EndRead();
	return OutTimes.Num() > 0;
}

/**
 * Waits before polling a memory query again, unless the last poll handed over a result. PollQuery hands over one
 * cell's allocations per call, and a sleep after each of a query's cells (about 1,500 on a 1 GB memory trace) cost
 * 23 s on Windows, where a 1 ms sleep lasts a 15.6 ms timer tick: this program never runs the engine's PreInit,
 * which raises the timer resolution.
 */
static void WaitForMoreResults(const TraceServices::IAllocationsProvider::FQueryStatus& Status)
{
	if (Status.Status != TraceServices::IAllocationsProvider::EQueryStatus::Available)
	{
		FPlatformProcess::SleepNoStats(0.001f);
	}
}

static bool MatchesAllocKinds(const TraceServices::IAllocationsProvider::FAllocation& Alloc, EMemoryAllocKinds Kinds)
{
	const EMemoryAllocKinds Kind = Alloc.IsHeap() ? EMemoryAllocKinds::Heaps
		: (Alloc.IsSwap() ? EMemoryAllocKinds::Swaps : EMemoryAllocKinds::Allocs);
	return EnumHasAnyFlags(Kinds, Kind);
}

namespace
{
	/**
	 * The bucket owning a time, in sorted bucket start times: the last bucket starting at or before the time, clamped
	 * to the first and last bucket, exactly as a binary search over every bucket finds it. The timeline looks up two
	 * times for each of millions of allocations, and a search over tens of thousands of buckets is a chain of
	 * dependent cache loads (3.8 times as slow on Windows, where MSVC compiles it without branches, as on Linux), so a
	 * table over evenly spaced times narrows each search to the few buckets near the time.
	 */
	class FBucketLookup
	{
	public:
		explicit FBucketLookup(TConstArrayView<double> InBucketTimes)
			: BucketTimes(InBucketTimes)
		{
			const int32 Num = BucketTimes.Num();
			if (Num == 0)
			{
				return;
			}
			First = BucketTimes[0];
			Last = BucketTimes[Num - 1];
			const double Span = Last - First;
			if (Num < 2 || !(Span > 0.0) || !FMath::IsFinite(Span))
			{
				return; // No table: Find searches every bucket.
			}
			NumSlots = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(Num) * 2, 1 << 22));
			SlotsPerSecond = NumSlots / Span;
			const double SlotSeconds = Span / NumSlots;
			CountAtSlot.SetNumUninitialized(NumSlots + 1);
			int32 Count = 0;
			for (int32 Slot = 0; Slot <= NumSlots; ++Slot)
			{
				const double SlotStart = First + Slot * SlotSeconds;
				while (Count < Num && !(SlotStart < BucketTimes[Count]))
				{
					++Count;
				}
				CountAtSlot[Slot] = Count;
			}
		}

		int32 Find(double Time) const
		{
			const int32 Num = BucketTimes.Num();
			if (!(Time < Last))
			{
				return Num - 1; // At or past the last bucket's start, or NaN, as the full search finds.
			}
			if (Time < First)
			{
				return 0;
			}
			if (NumSlots == 0)
			{
				return FMath::Clamp(Algo::UpperBound(BucketTimes, Time) - 1, 0, Num - 1);
			}
			// The buckets at or before Time number between the counts at the start of the slot before Time's slot
			// and at the end of the slot after it: one slot of margin on each side covers any rounding.
			const int32 Slot = FMath::Clamp(static_cast<int32>((Time - First) * SlotsPerSecond), 0, NumSlots - 1);
			const int32 Low = Slot > 0 ? CountAtSlot[Slot - 1] : 0;
			const int32 High = Slot + 2 <= NumSlots ? CountAtSlot[Slot + 2] : Num;
			const int32 Count = Low + Algo::UpperBound(BucketTimes.Slice(Low, High - Low), Time);
			return FMath::Clamp(Count - 1, 0, Num - 1);
		}

	private:
		TConstArrayView<double> BucketTimes;
		/** CountAtSlot[Slot]: the buckets starting at or before First + Slot * the slot width. */
		TArray<int32> CountAtSlot;
		double First = 0.0;
		double Last = 0.0;
		double SlotsPerSecond = 0.0;
		int32 NumSlots = 0;
	};
}

bool FInsightsTraceSession::GetMemoryTimelineForTag(EMemoryTimelineMetric Metric, const FString& TagFilter, EMemoryAllocKinds Kinds,
	TArray<double>& OutTimes, TArray<double>& OutValues, FString& OutError) const
{
	OutTimes.Reset();
	OutValues.Reset();
	OutError.Reset();

	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		return false;
	}

	const TraceServices::IAllocationsProvider* Provider =
		TraceServices::ReadAllocationsProvider(*AnalysisSession);
	if (!Provider)
	{
		return false;
	}

	Provider->BeginRead();

	// Sample times: the same bucket grid the unfiltered read enumerates. Only the times
	// are kept; the aggregate values are heap-wide and cannot be tag-scoped.
	int32 StartIndex = 0;
	int32 EndIndex = 0;
	Provider->GetTimelineIndexRange(TNumericLimits<double>::Lowest(), TNumericLimits<double>::Max(), StartIndex, EndIndex);

	TArray<double> BucketTimes;
	Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU64::MaxTotalAllocatedMemory, StartIndex, EndIndex,
		[&BucketTimes](double Time, double, uint64) { BucketTimes.Add(Time); });

	if (BucketTimes.Num() == 0)
	{
		Provider->EndRead();
		return false;
	}

	// Per-bucket signed deltas: +value in the bucket where a matching allocation starts,
	// -value in the bucket where it is freed. Never-freed allocations carry
	// EndTime = +infinity (AllocationsProvider.cpp) and simply stay resident. A prefix
	// sum then yields the tagged running total at each bucket boundary with O(buckets)
	// memory, instead of materialising and sorting two events per allocation.
	TArray<double> Deltas;
	Deltas.AddZeroed(BucketTimes.Num());

	// The bucket owning a given time is the last one starting at or before it; the final bucket
	// is open-ended, so times past it clamp there.
	const FBucketLookup Buckets(BucketTimes);

	// Rule Aaf with A=0 selects every allocation in the trace (allocated at or after the
	// trace start, freed any time after -- including never).
	TraceServices::IAllocationsProvider::FQueryParams Params;
	Params.Rule = TraceServices::IAllocationsProvider::EQueryRule::Aaf;
	Params.TimeA = 0.0;
	Params.TimeB = 0.0;
	Params.TimeC = 0.0;
	Params.TimeD = 0.0;

	TraceServices::IAllocationsProvider::FQueryHandle Handle = Provider->StartQuery(Params);

	// Same ceiling as RunMemoryGrowthQuery's default; the tool schema exposes no timeout_ms.
	constexpr int32 TimeoutMs = UE::InsightsMCP::MemoryDefaults::QueryTimeoutMs;
	const double StartSeconds = FPlatformTime::Seconds();
	const double TimeoutSeconds = TimeoutMs * 0.001;
	bool bTimedOut = false;
	bool bCancelled = false;

	// Tag ids repeat heavily across allocations; resolve each full path and its filter
	// decision once. Matching semantics are shared with RunMemoryGrowthQuery and the CLI
	// -memtag: case-insensitive substring on the tag full path.
	TMap<TraceServices::TagIdType, bool> TagMatchCache;

	while (true)
	{
		const auto Status = Provider->PollQuery(Handle);

		while (TraceServices::IAllocationsProvider::FQueryResult Result = Status.NextResult())
		{
			const uint32 N = Result->Num();
			for (uint32 i = 0; i < N; ++i)
			{
				const TraceServices::IAllocationsProvider::FAllocation* Alloc = Result->Get(i);
				if (!Alloc || !MatchesAllocKinds(*Alloc, Kinds))
				{
					continue;
				}

				const TraceServices::TagIdType TagId = Alloc->GetTag();
				bool* CachedMatch = TagMatchCache.Find(TagId);
				if (!CachedMatch)
				{
					const TCHAR* TagPath = Provider->GetTagFullPath(TagId);
					const FString TagPathStr = TagPath ? FString(TagPath) : FString();
					CachedMatch = &TagMatchCache.Add(TagId, TagFilter.IsEmpty() || TagPathStr.Contains(TagFilter));
				}
				if (!*CachedMatch)
				{
					continue;
				}

				const double Value = (Metric == EMemoryTimelineMetric::MaxTotalBytes)
					? static_cast<double>(Alloc->GetSize()) : 1.0;
				Deltas[Buckets.Find(Alloc->GetStartTime())] += Value;
				const double EndTime = Alloc->GetEndTime();
				if (FMath::IsFinite(EndTime))
				{
					Deltas[Buckets.Find(EndTime)] -= Value;
				}
			}
		}

		if (Status.Status == TraceServices::IAllocationsProvider::EQueryStatus::Done)
		{
			break;
		}
		if (FPlatformTime::Seconds() - StartSeconds > TimeoutSeconds)
		{
			bTimedOut = true;
			break;
		}
		// True once the client cancels the MCP request (FMcpServer).
		if (UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled())
		{
			bCancelled = true;
			break;
		}

		WaitForMoreResults(Status);
	}

	if (bTimedOut || bCancelled)
	{
		Provider->CancelQuery(Handle);
		Provider->EndRead();
		OutError = bCancelled
			? FString(TEXT("memory query cancelled"))
			: FString::Printf(TEXT("memory query timed out after %dms"), TimeoutMs);
		return false;
	}

	Provider->EndRead();

	OutTimes = MoveTemp(BucketTimes);
	OutValues.Reserve(Deltas.Num());
	double Running = 0.0;
	for (double Delta : Deltas)
	{
		Running += Delta;
		OutValues.Add(Running);
	}
	return true;
}

TArray<FString> FInsightsTraceSession::ResolveCallstack(uint32 CallstackId) const
{
	TArray<FString> Out;
	if (!AnalysisSession.IsValid())
	{
		return Out;
	}

	const TraceServices::ICallstacksProvider* Provider =
		TraceServices::ReadCallstacksProvider(*AnalysisSession);
	if (!Provider)
	{
		return Out;
	}

	const TraceServices::FCallstack* Callstack = Provider->GetCallstack(CallstackId);
	if (!Callstack || Callstack->Num() == 0)
	{
		return Out;
	}

	// FCallstack stores its frame count as a uint8 (see FCallstack::Init), so Num() is
	// always <= 255 and depth fits in a uint8 -- which is exactly what Addr()/Name() take.
	const uint8 N = static_cast<uint8>(Callstack->Num());
	Out.Reserve(N);
	for (uint8 FrameIndex = 0; FrameIndex < N; ++FrameIndex)
	{
		const uint64 Addr = Callstack->Addr(FrameIndex);
		const TCHAR* Name = Callstack->Name(FrameIndex);
		if (Name && *Name)
		{
			Out.Add(FString(Name));
		}
		else
		{
			Out.Add(FString::Printf(TEXT("0x%016llx"), static_cast<uint64>(Addr)));
		}
	}
	return Out;
}

// Map a rule name to the enum by case-sensitive comparison against each rule's
// LexToString form. A TMap<FString,...> cannot be used here: FString's default key
// funcs compare case-insensitively, so case-only variants (e.g. "aAf"/"afA"/"Aaf",
// "AaBf"/"aAfB") would collide. Matching against LexToString also keeps the accepted
// names in lockstep with the enum's own string form. Returns false if unrecognized.
static bool ParseQueryRule(const FString& Name, TraceServices::IAllocationsProvider::EQueryRule& OutRule)
{
	using EAllocQueryRule = TraceServices::IAllocationsProvider::EQueryRule;
	static const EAllocQueryRule AllRules[] = {
		EAllocQueryRule::aAf,    EAllocQueryRule::afA,    EAllocQueryRule::Aaf,    EAllocQueryRule::aAfB,
		EAllocQueryRule::AaBf,   EAllocQueryRule::aAfaBf, EAllocQueryRule::AfB,    EAllocQueryRule::AaB,
		EAllocQueryRule::AafB,   EAllocQueryRule::aABf,   EAllocQueryRule::AaBCf,  EAllocQueryRule::AaBfC,
		EAllocQueryRule::aABfC,  EAllocQueryRule::AaBCfD, EAllocQueryRule::AoB,    EAllocQueryRule::AiB,
	};
	for (EAllocQueryRule Rule : AllRules)
	{
		if (Name.Equals(LexToString(Rule), ESearchCase::CaseSensitive))
		{
			OutRule = Rule;
			return true;
		}
	}
	return false;
}

FMemoryGrowthResult FInsightsTraceSession::RunMemoryGrowthQuery(const FString& Rule,
	double TimeA, double TimeB, double TimeC, double TimeD,
	const FString& TagFilter, EMemoryAllocKinds Kinds,
	int32 TopTagsN, int32 TopCallstacksPerTagN, int32 TimeoutMs) const
{
	FMemoryGrowthResult Out;
	Out.TimeA = TimeA;
	Out.TimeB = TimeB;
	Out.TimeC = TimeC;
	Out.TimeD = TimeD;

	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("no memory data");
		return Out;
	}

	const TraceServices::IAllocationsProvider* Provider =
		TraceServices::ReadAllocationsProvider(*AnalysisSession);
	if (!Provider || !HasAllocationEvents(*Provider))
	{
		Out.ErrorMessage = TEXT("no memory data");
		return Out;
	}

	// Resolve the query rule. Empty defaults to AaBf (growth); an unrecognized
	// non-empty value is an error so typos surface instead of silently running growth.
	TraceServices::IAllocationsProvider::EQueryRule QueryRule =
		TraceServices::IAllocationsProvider::EQueryRule::AaBf;
	if (!Rule.IsEmpty() && !ParseQueryRule(Rule, QueryRule))
	{
		Out.ErrorMessage = FString::Printf(TEXT("unknown rule '%s'; valid: aAf, afA, Aaf, aAfB, AaBf, aAfaBf, AfB, AaB, AafB, aABf, AaBCf, AaBfC, aABfC, AaBCfD, AoB, AiB"), *Rule);
		return Out;
	}
	Out.Rule = LexToString(QueryRule);

	if (TimeA >= TimeB)
	{
		Out.ErrorMessage = TEXT("time_a must be strictly less than time_b");
		return Out;
	}
	const double Duration = SessionMetadata.TraceDurationSeconds;
	bool bClamped = false;
	auto ClampToBounds = [&](double& InOutTime)
	{
		if (InOutTime < 0.0)
		{
			InOutTime = 0.0;
			bClamped = true;
		}
		if (Duration > 0.0 && InOutTime > Duration)
		{
			InOutTime = Duration;
			bClamped = true;
		}
	};
	ClampToBounds(TimeA);
	ClampToBounds(TimeB);
	ClampToBounds(TimeC);
	ClampToBounds(TimeD);
	if (bClamped)
	{
		Out.Warnings.Add(TEXT("window clamped to trace bounds"));
	}
	if (TimeA >= TimeB)
	{
		Out.ErrorMessage = TEXT("time_a must be strictly less than time_b");
		return Out;
	}
	Out.TimeA = TimeA;
	Out.TimeB = TimeB;
	Out.TimeC = TimeC;
	Out.TimeD = TimeD;

	if (TopTagsN <= 0)
	{
		TopTagsN = UE::InsightsMCP::MemoryDefaults::TopTags;
	}
	if (TopCallstacksPerTagN <= 0)
	{
		TopCallstacksPerTagN = UE::InsightsMCP::MemoryDefaults::TopCallstacksPerTag;
	}
	if (TimeoutMs <= 0)
	{
		TimeoutMs = UE::InsightsMCP::MemoryDefaults::QueryTimeoutMs;
	}

	struct FInternalTagAgg
	{
		FString TagPath;
		uint64 Bytes = 0;
		uint64 Count = 0;
		TArray<FAllocationDetail> TopAllocs;
	};

	TMap<TraceServices::TagIdType, FInternalTagAgg> TagAggregates;

	Provider->BeginRead();
	TraceServices::IAllocationsProvider::FQueryParams Params;
	Params.Rule = QueryRule;
	Params.TimeA = TimeA;
	Params.TimeB = TimeB;
	Params.TimeC = TimeC;
	Params.TimeD = TimeD;

	TraceServices::IAllocationsProvider::FQueryHandle Handle = Provider->StartQuery(Params);

	const double StartSeconds = FPlatformTime::Seconds();
	const double TimeoutSeconds = TimeoutMs * 0.001;
	bool bTimedOut = false;
	bool bCancelled = false;

	while (true)
	{
		const auto Status = Provider->PollQuery(Handle);

		while (TraceServices::IAllocationsProvider::FQueryResult Result = Status.NextResult())
		{
			const uint32 N = Result->Num();
			for (uint32 i = 0; i < N; ++i)
			{
				const TraceServices::IAllocationsProvider::FAllocation* Alloc = Result->Get(i);
				if (!Alloc || !MatchesAllocKinds(*Alloc, Kinds))
				{
					continue;
				}

				const TraceServices::TagIdType TagId = Alloc->GetTag();

				// Look up tag path only when adding a new tag entry; for already-known
				// tags we reuse the cached path (and any prior filter decision).
				FInternalTagAgg* Existing = TagAggregates.Find(TagId);
				if (!Existing)
				{
					const TCHAR* TagPath = Provider->GetTagFullPath(TagId);
					FString TagPathStr = TagPath ? FString(TagPath) : FString();
					if (!TagFilter.IsEmpty() && !TagPathStr.Contains(TagFilter))
					{
						continue;
					}
					FInternalTagAgg NewAgg;
					NewAgg.TagPath = MoveTemp(TagPathStr);
					Existing = &TagAggregates.Add(TagId, MoveTemp(NewAgg));
				}
				FInternalTagAgg& Agg = *Existing;
				const uint64 Size = Alloc->GetSize();
				Agg.Bytes += Size;
				Agg.Count += 1;
				Out.TotalGrowthBytes += Size;
				Out.AllocCountGrown += 1;

				// Maintain the top-N largest allocations per tag (small linear scan).
				if (Agg.TopAllocs.Num() < TopCallstacksPerTagN)
				{
					FAllocationDetail Detail;
					Detail.Size = Size;
					Detail.Address = Alloc->GetAddress();
					Detail.StartTime = Alloc->GetStartTime();
					Detail.CallstackId = Alloc->GetAllocCallstackId();
					Agg.TopAllocs.Add(MoveTemp(Detail));
				}
				else
				{
					int32 MinIndex = 0;
					for (int32 k = 1; k < Agg.TopAllocs.Num(); ++k)
					{
						if (Agg.TopAllocs[k].Size < Agg.TopAllocs[MinIndex].Size)
						{
							MinIndex = k;
						}
					}
					if (Size > Agg.TopAllocs[MinIndex].Size)
					{
						FAllocationDetail Detail;
						Detail.Size = Size;
						Detail.Address = Alloc->GetAddress();
						Detail.StartTime = Alloc->GetStartTime();
						Detail.CallstackId = Alloc->GetAllocCallstackId();
						Agg.TopAllocs[MinIndex] = MoveTemp(Detail);
					}
				}
			}
		}

		if (Status.Status == TraceServices::IAllocationsProvider::EQueryStatus::Done)
		{
			break;
		}
		if (FPlatformTime::Seconds() - StartSeconds > TimeoutSeconds)
		{
			bTimedOut = true;
			break;
		}
		// True once the client cancels the MCP request (FMcpServer).
		if (UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled())
		{
			bCancelled = true;
			break;
		}

		WaitForMoreResults(Status);
	}

	if (bTimedOut || bCancelled)
	{
		Provider->CancelQuery(Handle);
		Provider->EndRead();
		Out.ErrorMessage = bCancelled
			? FString(TEXT("memory query cancelled"))
			: FString::Printf(TEXT("memory query timed out after %dms; reduce window size or increase timeout_ms"), TimeoutMs);
		return Out;
	}

	// Materialise tags: copy to output array with full path strings, sort by bytes desc,
	// truncate, then sort each tag's TopAllocs by size desc.
	TArray<FTagGrowth> TagOut;
	TagOut.Reserve(TagAggregates.Num());
	for (TPair<TraceServices::TagIdType, FInternalTagAgg>& TagEntry : TagAggregates)
	{
		FTagGrowth Growth;
		Growth.TagPath = MoveTemp(TagEntry.Value.TagPath);
		Growth.Bytes = TagEntry.Value.Bytes;
		Growth.AllocCount = TagEntry.Value.Count;

		TagEntry.Value.TopAllocs.Sort([](const FAllocationDetail& A, const FAllocationDetail& B)
		{
			return A.Size > B.Size;
		});
		Growth.TopAllocations = MoveTemp(TagEntry.Value.TopAllocs);

		TagOut.Add(MoveTemp(Growth));
	}
	Provider->EndRead();

	TagOut.Sort([](const FTagGrowth& A, const FTagGrowth& B) { return A.Bytes > B.Bytes; });
	if (TopTagsN > 0 && TagOut.Num() > TopTagsN)
	{
		TagOut.SetNum(TopTagsN);
	}

	// Resolve callstacks for surviving top allocations of surviving tags. Frames where the
	// symbol resolver found the PDB come back as function names; frames it didn't are emitted
	// as raw "0x..." addresses. Set UE_INSIGHTS_SYMBOL_PATH or _NT_SYMBOL_PATH to add PDB
	// search paths for modules the symbol cache cannot find by default.
	int32 NameFrameCount = 0;
	int32 AddrFrameCount = 0;
	for (FTagGrowth& Tag : TagOut)
	{
		for (FAllocationDetail& A : Tag.TopAllocations)
		{
			if (A.CallstackId != 0)
			{
				A.Callstack = ResolveCallstack(A.CallstackId);
				for (const FString& Frame : A.Callstack)
				{
					if (Frame.StartsWith(TEXT("0x")))
					{
						++AddrFrameCount;
					}
					else
					{
						++NameFrameCount;
					}
				}
			}
		}
	}
	if (NameFrameCount == 0 && AddrFrameCount > 0)
	{
		Out.Warnings.Add(TEXT("no callstack frames resolved to symbols; set UE_INSIGHTS_SYMBOL_PATH or _NT_SYMBOL_PATH to PDB search paths"));
	}
	else if (AddrFrameCount > 0 && NameFrameCount > 0)
	{
		Out.Warnings.Add(FString::Printf(TEXT("partial symbol resolution: %d frames named, %d frames remain as raw addresses (missing PDBs)"),
			NameFrameCount, AddrFrameCount));
	}

	Out.Tags = MoveTemp(TagOut);
	Out.bSuccess = true;
	return Out;
}

FPackageMemoryResult FInsightsTraceSession::RunPackageMemoryQuery(double TimeA, const FString& PackageFilter, int32 TopN, int32 TimeoutMs) const
{
	FPackageMemoryResult Out;
	Out.TimeA = TimeA;
	Out.PackageFilter = PackageFilter;

	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("no memory data");
		return Out;
	}

	const TraceServices::IAllocationsProvider* Provider = TraceServices::ReadAllocationsProvider(*AnalysisSession);
	const TraceServices::IMetadataProvider* MetaProvider = TraceServices::ReadMetadataProvider(*AnalysisSession);
	const TraceServices::IDefinitionProvider* DefProvider = TraceServices::ReadDefinitionProvider(*AnalysisSession);
	if (!Provider || !MetaProvider || !DefProvider)
	{
		Out.ErrorMessage = TEXT("no memory data");
		return Out;
	}

	// Resolve the Asset metadata schema (registered once; pointer stable afterwards).
	uint16 AssetMetadataType;
	const TraceServices::FMetadataSchema* Schema = nullptr;
	{
		TraceServices::FProviderReadScopeLock MetaSchemaLock(*MetaProvider);
		AssetMetadataType = MetaProvider->GetRegisteredMetadataType(TEXT("Asset"));
		if (AssetMetadataType == TraceServices::IMetadataProvider::InvalidMetadataType)
		{
			Out.ErrorMessage = TEXT("trace has no Asset metadata (capture with the assetmetadata channel)");
			return Out;
		}
		Schema = MetaProvider->GetRegisteredMetadataSchema(AssetMetadataType);
		if (!Schema)
		{
			Out.ErrorMessage = TEXT("Asset metadata schema unavailable");
			return Out;
		}
	}

	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::MemoryDefaults::TopPackages;
	}
	if (TimeoutMs <= 0)
	{
		TimeoutMs = UE::InsightsMCP::MemoryDefaults::PackageQueryTimeoutMs;
	}

	TMap<FString, FPackageMemory> PackageAgg;

	Provider->BeginRead();

	TraceServices::IAllocationsProvider::FQueryParams Params;
	Params.Rule = TraceServices::IAllocationsProvider::EQueryRule::aAf; // active allocs at A
	Params.TimeA = TimeA;
	Params.TimeB = TimeA; // aAf uses only TimeA
	Params.TimeC = 0.0;
	Params.TimeD = 0.0;

	TraceServices::IAllocationsProvider::FQueryHandle Handle = Provider->StartQuery(Params);

	const double StartSeconds = FPlatformTime::Seconds();
	const double TimeoutSeconds = TimeoutMs * 0.001;
	bool bTimedOut = false;
	bool bCancelled = false;

	while (true)
	{
		const TraceServices::IAllocationsProvider::FQueryStatus Status = Provider->PollQuery(Handle);

		// Hold the metadata read lock across the batch; the string resolution below
		// additionally locks the definition provider.
		{
			TraceServices::FProviderReadScopeLock MetaBatchLock(*MetaProvider);

			while (TraceServices::IAllocationsProvider::FQueryResult Result = Status.NextResult())
			{
				const uint32 N = Result->Num();
				for (uint32 i = 0; i < N; ++i)
				{
					const TraceServices::IAllocationsProvider::FAllocation* Alloc = Result->Get(i);
					if (!Alloc)
					{
						continue;
					}

					// Match Insights' Asset (Package) view defaults.
					if (Alloc->IsHeap() || Alloc->IsSwap())
					{
						continue;
					}

					const uint32 MetadataId = Alloc->GetMetadataId();
					if (MetadataId == TraceServices::IMetadataProvider::InvalidMetadataId)
					{
						continue;
					}

					FString Package;
					MetaProvider->EnumerateMetadata(Alloc->GetAllocThreadId(), MetadataId,
						[AssetMetadataType, Schema, DefProvider, &Package]
						(uint32 StackDepth, uint16 Type, const void* Data, uint32 Size) -> bool
						{
							if (Type == AssetMetadataType)
							{
								TraceServices::FProviderReadScopeLock DefReadLock(*DefProvider);
								const TraceServices::FMetadataSchema::FReader Reader = Schema->Reader();
								// Field 2 = Package (AssetMetadataTrace.h schema).
								const UE::Trace::FEventRef32* PackageNameRef = Reader.GetValueAs<UE::Trace::FEventRef32>(static_cast<const uint8*>(Data), 2);
								if (PackageNameRef)
								{
									const TraceServices::FStringDefinition* PackageDef = DefProvider->Get<TraceServices::FStringDefinition>(*PackageNameRef);
									if (PackageDef && PackageDef->Display && *PackageDef->Display != TEXT('\0'))
									{
										Package = FString(PackageDef->Display);
									}
								}
								return false; // innermost Asset scope wins; stop walking
							}
							return true;
						});

					if (Package.IsEmpty())
					{
						continue;
					}
					if (!PackageFilter.IsEmpty() && !Package.Contains(PackageFilter, ESearchCase::CaseSensitive))
					{
						continue;
					}

					const uint64 AllocSize = Alloc->GetSize();
					FPackageMemory& Agg = PackageAgg.FindOrAdd(Package);
					if (Agg.Package.IsEmpty())
					{
						Agg.Package = Package;
					}
					Agg.Bytes += AllocSize;
					Agg.AllocCount += 1;
					Out.TotalBytes += AllocSize;
					Out.MatchAllocCount += 1;
				}
			}
		}

		if (Status.Status == TraceServices::IAllocationsProvider::EQueryStatus::Done)
		{
			break;
		}
		if (FPlatformTime::Seconds() - StartSeconds > TimeoutSeconds)
		{
			bTimedOut = true;
			break;
		}
		// True once the client cancels the MCP request (FMcpServer).
		if (UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled())
		{
			bCancelled = true;
			break;
		}
		WaitForMoreResults(Status);
	}

	Provider->CancelQuery(Handle);
	Provider->EndRead();

	if (bTimedOut || bCancelled)
	{
		Out.ErrorMessage = bCancelled
			? FString(TEXT("memory query cancelled"))
			: FString::Printf(TEXT("memory query timed out after %dms; increase timeout_ms"), TimeoutMs);
		return Out;
	}

	PackageAgg.GenerateValueArray(Out.Packages);
	Out.Packages.Sort([](const FPackageMemory& A, const FPackageMemory& B) { return A.Bytes > B.Bytes; });
	if (Out.Packages.Num() > TopN)
	{
		Out.Packages.SetNum(TopN);
	}

	Out.bSuccess = true;
	return Out;
}

namespace
{
	// Resolves an allocation's innermost Asset-metadata Package to an interned group index,
	// applying the package filter and the package/mount grouping on the way. INDEX_NONE means
	// "no package, or filtered out".
	//
	// Keyed by (AllocThreadId, MetadataId) because metadata ids are scoped per thread. The cache
	// hit rate is very high -- one metadata scope covers every allocation made while loading an
	// asset -- and what it skips (the EnumerateMetadata walk, the definition read lock, the
	// FString construction) is the dominant per-allocation cost.
	class FPackageGroupResolver
	{
	public:
		/** Bucket for packages that are not under a mount; see MountOf. */
		static constexpr const TCHAR* NoMountGroupName = TEXT("(no mount)");

		FPackageGroupResolver(
			const TraceServices::IMetadataProvider& InMetaProvider,
			const TraceServices::IDefinitionProvider& InDefProvider,
			uint16 InAssetMetadataType,
			const TraceServices::FMetadataSchema& InSchema,
			const FString& InPackageFilter,
			EPackageGrouping InGrouping)
			: MetaProvider(InMetaProvider)
			, DefProvider(InDefProvider)
			, Schema(InSchema)
			, PackageFilter(InPackageFilter)
			, AssetMetadataType(InAssetMetadataType)
			, Grouping(InGrouping)
		{
		}

		int32 Resolve(uint32 AllocThreadId, uint32 MetadataId)
		{
			const uint64 Key = (static_cast<uint64>(AllocThreadId) << 32) | static_cast<uint64>(MetadataId);
			if (const int32* Cached = MetaCache.Find(Key))
			{
				return *Cached;
			}

			const FString Package = ReadPackage(AllocThreadId, MetadataId);

			int32 GroupIndex = INDEX_NONE;
			if (!Package.IsEmpty() &&
				(PackageFilter.IsEmpty() || Package.Contains(PackageFilter, ESearchCase::CaseSensitive)))
			{
				const FString GroupName = (Grouping == EPackageGrouping::Mount) ? MountOf(Package) : Package;
				if (const int32* Existing = NameToIndex.Find(GroupName))
				{
					GroupIndex = *Existing;
				}
				else
				{
					GroupIndex = Names.Add(GroupName);
					NameToIndex.Add(GroupName, GroupIndex);
				}
			}

			MetaCache.Add(Key, GroupIndex);
			return GroupIndex;
		}

		const TArray<FString>& GetGroupNames() const
		{
			return Names;
		}

	private:
		// "/MyPlugin/Sub/Asset" -> "MyPlugin". Not every Asset-metadata package path is a mounted
		// content path -- some are relative file paths ("../../../MyProject/Plugins/.../Foo.ini")
		// -- and returning those verbatim would let a config file masquerade as a plugin. They
		// share one visible bucket so the group totals still add up to total_bytes.
		static FString MountOf(const FString& Package)
		{
			if (Package.Len() < 2 || Package[0] != TEXT('/'))
			{
				return NoMountGroupName;
			}
			int32 End = Package.Len();
			for (int32 Index = 1; Index < Package.Len(); ++Index)
			{
				if (Package[Index] == TEXT('/'))
				{
					End = Index;
					break;
				}
			}
			return End > 1 ? Package.Mid(1, End - 1) : FString(NoMountGroupName);
		}

		FString ReadPackage(uint32 AllocThreadId, uint32 MetadataId) const
		{
			FString Package;
			MetaProvider.EnumerateMetadata(AllocThreadId, MetadataId,
				[this, &Package](uint32 /*StackDepth*/, uint16 Type, const void* Data, uint32 /*Size*/) -> bool
				{
					if (Type != AssetMetadataType)
					{
						return true;
					}

					TraceServices::FProviderReadScopeLock DefReadLock(DefProvider);
					const TraceServices::FMetadataSchema::FReader Reader = Schema.Reader();
					// Field 2 = Package (AssetMetadataTrace.h schema).
					const UE::Trace::FEventRef32* PackageNameRef =
						Reader.GetValueAs<UE::Trace::FEventRef32>(static_cast<const uint8*>(Data), 2);
					if (PackageNameRef)
					{
						const TraceServices::FStringDefinition* PackageDef =
							DefProvider.Get<TraceServices::FStringDefinition>(*PackageNameRef);
						if (PackageDef && PackageDef->Display && *PackageDef->Display != TEXT('\0'))
						{
							Package = FString(PackageDef->Display);
						}
					}
					return false; // innermost Asset scope wins; stop walking
				});
			return Package;
		}

		const TraceServices::IMetadataProvider& MetaProvider;
		const TraceServices::IDefinitionProvider& DefProvider;
		const TraceServices::FMetadataSchema& Schema;
		const FString PackageFilter;
		const uint16 AssetMetadataType;
		const EPackageGrouping Grouping;

		TMap<uint64, int32> MetaCache;
		TMap<FString, int32> NameToIndex;
		TArray<FString> Names;
	};

	// One change in a group's curve; a prefix sum rebuilds the curve from them. Storage scales
	// with change points rather than groups x samples, which a package-grouped sweep needs --
	// tens of thousands of groups over a dense grid would be gigabytes as a dense matrix.
	struct FGroupDelta
	{
		int64 Bytes = 0;
		int32 SampleIndex = 0;
		int32 AllocCount = 0;
	};

	// A group's peak over the sample grid, indexed by resolver group index while ranking.
	struct FGroupPeak
	{
		uint64 Bytes = 0;
		uint64 AllocCount = 0; // alloc count at the peak-bytes sample
		double Time = 0.0;
	};

	// A group's bytes/count at one sample, used while building a Sampled-mode sample.
	struct FSampleAggregate
	{
		uint64 Bytes = 0;
		uint64 AllocCount = 0;
	};

	// Runs one allocation query to completion, calling Visit for each non-heap, non-swap
	// allocation. Visit runs under the metadata read lock, matching RunPackageMemoryQuery.
	// Returns false if the deadline passed, or the client cancelled the MCP request, before the
	// query finished.
	template <typename VisitFn>
	bool VisitQueryAllocations(
		const TraceServices::IAllocationsProvider& Provider,
		const TraceServices::IMetadataProvider& MetaProvider,
		const TraceServices::IAllocationsProvider::FQueryParams& Params,
		double DeadlineSeconds,
		uint64& InOutScannedCount,
		VisitFn&& Visit)
	{
		TraceServices::IAllocationsProvider::FQueryHandle Handle = Provider.StartQuery(Params);

		bool bCompleted = true;
		while (true)
		{
			const TraceServices::IAllocationsProvider::FQueryStatus Status = Provider.PollQuery(Handle);

			{
				TraceServices::FProviderReadScopeLock MetaBatchLock(MetaProvider);

				while (TraceServices::IAllocationsProvider::FQueryResult Result = Status.NextResult())
				{
					const uint32 ResultCount = Result->Num();
					InOutScannedCount += ResultCount;
					for (uint32 Index = 0; Index < ResultCount; ++Index)
					{
						const TraceServices::IAllocationsProvider::FAllocation* Alloc = Result->Get(Index);
						if (!Alloc)
						{
							continue;
						}
						// Match Insights' Asset (Package) view defaults.
						if (Alloc->IsHeap() || Alloc->IsSwap())
						{
							continue;
						}
						Visit(*Alloc);
					}
				}
			}

			if (Status.Status == TraceServices::IAllocationsProvider::EQueryStatus::Done)
			{
				break;
			}
			// Stops at the deadline, or once the client cancels the MCP request (FMcpServer).
			if (FPlatformTime::Seconds() > DeadlineSeconds ||
				UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled())
			{
				bCompleted = false;
				break;
			}
			WaitForMoreResults(Status);
		}

		Provider.CancelQuery(Handle);
		return bCompleted;
	}
}

bool FInsightsTraceSession::GetMemoryTimeRange(double& OutStart, double& OutEnd) const
{
	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		return false;
	}

	const TraceServices::IAllocationsProvider* Provider = TraceServices::ReadAllocationsProvider(*AnalysisSession);
	if (!Provider)
	{
		return false;
	}

	Provider->BeginRead();

	int32 StartIndex = 0;
	int32 EndIndex = 0;
	Provider->GetTimelineIndexRange(TNumericLimits<double>::Lowest(), TNumericLimits<double>::Max(), StartIndex, EndIndex);

	bool bAny = false;
	double First = 0.0;
	double Last = 0.0;
	Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU64::MaxTotalAllocatedMemory, StartIndex, EndIndex,
		[&bAny, &First, &Last](double Time, double, uint64)
		{
			if (!bAny)
			{
				First = Time;
				bAny = true;
			}
			Last = Time;
		});

	Provider->EndRead();

	if (!bAny)
	{
		return false;
	}
	OutStart = First;
	OutEnd = Last;
	return true;
}

FPackageMemorySeriesResult FInsightsTraceSession::RunPackageMemorySeriesQuery(const FPackageMemorySeriesParams& Params) const
{
	FPackageMemorySeriesResult Out;
	Out.PackageFilter = Params.PackageFilter;
	Out.Grouping = Params.Grouping;
	Out.Mode = Params.Mode;
	Out.Times = Params.Times;

	const double StartSeconds = FPlatformTime::Seconds();

	const int32 NumSamples = Params.Times.Num();
	if (NumSamples == 0)
	{
		Out.ErrorMessage = TEXT("no sample times");
		return Out;
	}
	if (!bHasMemoryData || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("no memory data");
		return Out;
	}

	const TraceServices::IAllocationsProvider* Provider = TraceServices::ReadAllocationsProvider(*AnalysisSession);
	const TraceServices::IMetadataProvider* MetaProvider = TraceServices::ReadMetadataProvider(*AnalysisSession);
	const TraceServices::IDefinitionProvider* DefProvider = TraceServices::ReadDefinitionProvider(*AnalysisSession);
	if (!Provider || !MetaProvider || !DefProvider)
	{
		Out.ErrorMessage = TEXT("no memory data");
		return Out;
	}

	// Resolve the Asset metadata schema (registered once; pointer stable afterwards).
	uint16 AssetMetadataType;
	const TraceServices::FMetadataSchema* Schema = nullptr;
	{
		TraceServices::FProviderReadScopeLock MetaSchemaLock(*MetaProvider);
		AssetMetadataType = MetaProvider->GetRegisteredMetadataType(TEXT("Asset"));
		if (AssetMetadataType == TraceServices::IMetadataProvider::InvalidMetadataType)
		{
			Out.ErrorMessage = TEXT("trace has no Asset metadata (capture with the assetmetadata channel)");
			return Out;
		}
		Schema = MetaProvider->GetRegisteredMetadataSchema(AssetMetadataType);
		if (!Schema)
		{
			Out.ErrorMessage = TEXT("Asset metadata schema unavailable");
			return Out;
		}
	}

	const int32 TopN = Params.TopN > 0 ? Params.TopN : UE::InsightsMCP::MemoryDefaults::TopPackages;
	const int32 SeriesTopN = Params.SeriesTopN > 0 ? Params.SeriesTopN : UE::InsightsMCP::MemoryDefaults::SeriesTopPackages;
	const int32 TimeoutMs = Params.TimeoutMs > 0 ? Params.TimeoutMs : UE::InsightsMCP::MemoryDefaults::SeriesQueryTimeoutMs;
	const double DeadlineSeconds = StartSeconds + TimeoutMs * 0.001;

	FPackageGroupResolver Resolver(*MetaProvider, *DefProvider, AssetMetadataType, *Schema,
		Params.PackageFilter, Params.Grouping);

	// Deltas are indexed 0..NumSamples; index NumSamples is the "stopped covering" sentinel
	// so an allocation live at the last sample needs no special case.
	TArray<TArray<FGroupDelta>> GroupDeltas;
	TArray<int64> TotalByteDeltas;
	TArray<int64> TotalCountDeltas;
	TotalByteDeltas.AddZeroed(NumSamples + 1);
	TotalCountDeltas.AddZeroed(NumSamples + 1);

	// Deltas at one sample index sum, so folding into a recent entry at that index is exact. An
	// interval appends a +size then a -size, so the match is usually the entry before last; the
	// two-deep look-back is what keeps a group's array sized by change points, not allocations.
	auto AddGroupDelta = [&GroupDeltas](int32 GroupIndex, int32 SampleIndex, int64 Bytes, int32 AllocCount)
	{
		if (GroupIndex >= GroupDeltas.Num())
		{
			GroupDeltas.SetNum(GroupIndex + 1);
		}
		TArray<FGroupDelta>& Deltas = GroupDeltas[GroupIndex];
		const int32 LookBackStart = FMath::Max(0, Deltas.Num() - 2);
		for (int32 Index = Deltas.Num() - 1; Index >= LookBackStart; --Index)
		{
			if (Deltas[Index].SampleIndex == SampleIndex)
			{
				Deltas[Index].Bytes += Bytes;
				Deltas[Index].AllocCount += AllocCount;
				return;
			}
		}
		Deltas.Add(FGroupDelta{ Bytes, SampleIndex, AllocCount });
	};

	auto AddInterval = [&TotalByteDeltas, &TotalCountDeltas, &AddGroupDelta]
		(int32 GroupIndex, int32 FirstIndex, int32 LastIndex, uint64 Size)
	{
		const int64 SignedSize = static_cast<int64>(Size);
		AddGroupDelta(GroupIndex, FirstIndex, SignedSize, 1);
		AddGroupDelta(GroupIndex, LastIndex + 1, -SignedSize, -1);
		TotalByteDeltas[FirstIndex] += SignedSize;
		TotalByteDeltas[LastIndex + 1] -= SignedSize;
		TotalCountDeltas[FirstIndex] += 1;
		TotalCountDeltas[LastIndex + 1] -= 1;
	};

	const double FirstTime = Params.Times[0];
	const double LastTime = Params.Times.Last();

	Provider->BeginRead();

	// Lifetime reads every allocation event in the range once, sampled reads the live set once
	// per sample; the trace's own timeline counters give both magnitudes without measuring.
	if (Params.Mode == EPackageSeriesMode::Auto)
	{
		int32 RangeStartIndex = 0;
		int32 RangeEndIndex = 0;
		Provider->GetTimelineIndexRange(FirstTime, LastTime, RangeStartIndex, RangeEndIndex);

		uint64 AllocEvents = 0;
		uint32 PeakLiveAllocs = 0;
		Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU32::AllocEvents,
			RangeStartIndex, RangeEndIndex,
			[&AllocEvents](double, double, uint32 Value) { AllocEvents += Value; });
		Provider->EnumerateTimeline(TraceServices::IAllocationsProvider::ETimelineU32::MaxLiveAllocations,
			RangeStartIndex, RangeEndIndex,
			[&PeakLiveAllocs](double, double, uint32 Value) { PeakLiveAllocs = FMath::Max(PeakLiveAllocs, Value); });

		const uint64 LifetimeWork = AllocEvents * UE::InsightsMCP::MemoryDefaults::SeriesHistoricalScanWeight + PeakLiveAllocs;
		const uint64 SampledWork = static_cast<uint64>(NumSamples) * PeakLiveAllocs;

		Out.Mode = (PeakLiveAllocs > 0 && SampledWork < LifetimeWork)
			? EPackageSeriesMode::Sampled
			: EPackageSeriesMode::Lifetime;
		Out.Warnings.Add(FString::Printf(
			TEXT("mode=auto chose '%s' for %d samples (lifetime ~%llu weighted allocs to scan, sampled ~%llu); pass mode explicitly to override"),
			Out.Mode == EPackageSeriesMode::Sampled ? TEXT("sampled") : TEXT("lifetime"),
			NumSamples, LifetimeWork, SampledWork));
	}

	bool bCompleted = true;

	if (Out.Mode == EPackageSeriesMode::Lifetime)
	{
		// Every allocation resident at any sample is either live at Times[0] (rule aAf) or born
		// after it (rule AaB, bounded by the last sample). The rules overlap on allocations
		// starting exactly at Times[0], which the AaB pass drops to keep the sets disjoint.
		// Intervals map onto the grid with the comparison aAf uses, so every sample matches
		// RunPackageMemoryQuery at that time.
		auto Bucket = [&Resolver, &Params, NumSamples, &Out, &AddInterval]
			(const TraceServices::IAllocationsProvider::FAllocation& Alloc)
		{
			const uint32 MetadataId = Alloc.GetMetadataId();
			if (MetadataId == TraceServices::IMetadataProvider::InvalidMetadataId)
			{
				return;
			}
			const int32 GroupIndex = Resolver.Resolve(Alloc.GetAllocThreadId(), MetadataId);
			if (GroupIndex == INDEX_NONE)
			{
				return;
			}

			// First sample at or after the allocation, last sample at or before the free.
			// A never-freed allocation carries EndTime = +infinity and runs to the end.
			const int32 FirstIndex = Algo::LowerBound(Params.Times, Alloc.GetStartTime());
			if (FirstIndex >= NumSamples)
			{
				return;
			}
			const int32 LastIndex = Algo::UpperBound(Params.Times, Alloc.GetEndTime()) - 1;
			if (LastIndex < FirstIndex)
			{
				return;
			}

			Out.MatchedAllocCount += 1;
			AddInterval(GroupIndex, FirstIndex, LastIndex, Alloc.GetSize());
		};

		TraceServices::IAllocationsProvider::FQueryParams ResidentParams;
		ResidentParams.Rule = TraceServices::IAllocationsProvider::EQueryRule::aAf;
		ResidentParams.TimeA = FirstTime;
		ResidentParams.TimeB = FirstTime;
		ResidentParams.TimeC = 0.0;
		ResidentParams.TimeD = 0.0;
		bCompleted = VisitQueryAllocations(*Provider, *MetaProvider, ResidentParams, DeadlineSeconds,
			Out.ScannedAllocCount, Bucket);

		if (bCompleted && LastTime > FirstTime)
		{
			// The sweep's dominant cost: every allocation event in the range, but independent
			// of the sample count.
			TraceServices::IAllocationsProvider::FQueryParams BornParams;
			BornParams.Rule = TraceServices::IAllocationsProvider::EQueryRule::AaB;
			BornParams.TimeA = FirstTime;
			BornParams.TimeB = LastTime;
			BornParams.TimeC = 0.0;
			BornParams.TimeD = 0.0;
			bCompleted = VisitQueryAllocations(*Provider, *MetaProvider, BornParams, DeadlineSeconds,
				Out.ScannedAllocCount,
				[&Bucket, FirstTime](const TraceServices::IAllocationsProvider::FAllocation& Alloc)
				{
					if (Alloc.GetStartTime() <= FirstTime)
					{
						return; // already counted by the aAf pass
					}
					Bucket(Alloc);
				});
		}
	}
	else
	{
		// Reference path: the residency scan RunPackageMemoryQuery does, once per sample,
		// differenced into the same delta form so both modes finalise identically.
		TMap<int32, FSampleAggregate> Previous;
		TMap<int32, FSampleAggregate> Current;

		for (int32 SampleIndex = 0; SampleIndex < NumSamples && bCompleted; ++SampleIndex)
		{
			Current.Reset();

			TraceServices::IAllocationsProvider::FQueryParams SampleParams;
			SampleParams.Rule = TraceServices::IAllocationsProvider::EQueryRule::aAf;
			SampleParams.TimeA = Params.Times[SampleIndex];
			SampleParams.TimeB = Params.Times[SampleIndex];
			SampleParams.TimeC = 0.0;
			SampleParams.TimeD = 0.0;

			bCompleted = VisitQueryAllocations(*Provider, *MetaProvider, SampleParams, DeadlineSeconds,
				Out.ScannedAllocCount,
				[&Resolver, &Current, &Out](const TraceServices::IAllocationsProvider::FAllocation& Alloc)
				{
					const uint32 MetadataId = Alloc.GetMetadataId();
					if (MetadataId == TraceServices::IMetadataProvider::InvalidMetadataId)
					{
						return;
					}
					const int32 GroupIndex = Resolver.Resolve(Alloc.GetAllocThreadId(), MetadataId);
					if (GroupIndex == INDEX_NONE)
					{
						return;
					}
					FSampleAggregate& Aggregate = Current.FindOrAdd(GroupIndex);
					Aggregate.Bytes += Alloc.GetSize();
					Aggregate.AllocCount += 1;
					Out.MatchedAllocCount += 1;
				});

			if (!bCompleted)
			{
				break;
			}

			for (const TPair<int32, FSampleAggregate>& Pair : Current)
			{
				const FSampleAggregate* Before = Previous.Find(Pair.Key);
				const int64 ByteDelta = static_cast<int64>(Pair.Value.Bytes) - (Before ? static_cast<int64>(Before->Bytes) : 0);
				const int64 CountDelta = static_cast<int64>(Pair.Value.AllocCount) - (Before ? static_cast<int64>(Before->AllocCount) : 0);
				if (ByteDelta == 0 && CountDelta == 0)
				{
					continue;
				}
				AddGroupDelta(Pair.Key, SampleIndex, ByteDelta, static_cast<int32>(CountDelta));
				TotalByteDeltas[SampleIndex] += ByteDelta;
				TotalCountDeltas[SampleIndex] += CountDelta;
			}
			// Groups that were resident at the previous sample and are gone at this one.
			for (const TPair<int32, FSampleAggregate>& Pair : Previous)
			{
				if (Current.Contains(Pair.Key))
				{
					continue;
				}
				AddGroupDelta(Pair.Key, SampleIndex, -static_cast<int64>(Pair.Value.Bytes),
					-static_cast<int32>(Pair.Value.AllocCount));
				TotalByteDeltas[SampleIndex] -= static_cast<int64>(Pair.Value.Bytes);
				TotalCountDeltas[SampleIndex] -= static_cast<int64>(Pair.Value.AllocCount);
			}

			Swap(Previous, Current);
		}
	}

	Provider->EndRead();

	if (!bCompleted)
	{
		Out.ErrorMessage = UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled()
			? FString(TEXT("memory query cancelled"))
			: FString::Printf(TEXT("memory query timed out after %dms; increase timeout_ms"), TimeoutMs);
		return Out;
	}

	// Totals: prefix-sum the whole-range deltas. The sentinel slot is not a sample.
	Out.TotalBytes.Reserve(NumSamples);
	Out.TotalAllocCounts.Reserve(NumSamples);
	int64 RunningBytes = 0;
	int64 RunningCount = 0;
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		RunningBytes += TotalByteDeltas[SampleIndex];
		RunningCount += TotalCountDeltas[SampleIndex];
		const uint64 SampleBytes = static_cast<uint64>(FMath::Max<int64>(RunningBytes, 0));
		Out.TotalBytes.Add(SampleBytes);
		Out.TotalAllocCounts.Add(static_cast<uint64>(FMath::Max<int64>(RunningCount, 0)));
		if (SampleBytes > Out.PeakTotalBytes)
		{
			Out.PeakTotalBytes = SampleBytes;
			Out.PeakTotalTime = Params.Times[SampleIndex];
		}
	}

	// Peaks are taken for every group before any cut, so the ranking and the reported peaks are
	// exact however few curves get materialised. Ranking by group index keeps the deltas, which
	// are indexed the same way, reachable after the sort reorders the groups.
	const TArray<FString>& GroupNames = Resolver.GetGroupNames();
	TArray<FGroupPeak> Peaks;
	Peaks.AddDefaulted(GroupDeltas.Num());
	TArray<int32> Ranked;
	Ranked.Reserve(GroupDeltas.Num());

	for (int32 GroupIndex = 0; GroupIndex < GroupDeltas.Num(); ++GroupIndex)
	{
		TArray<FGroupDelta>& Deltas = GroupDeltas[GroupIndex];
		if (Deltas.Num() == 0)
		{
			continue;
		}
		// Lifetime mode appends out of order (one allocation touches two sample indices);
		// Sampled mode is already ascending.
		Deltas.Sort([](const FGroupDelta& A, const FGroupDelta& B) { return A.SampleIndex < B.SampleIndex; });

		// The curve only changes at a delta, so evaluating it right after each change point
		// visits every distinct value it takes.
		FGroupPeak& Peak = Peaks[GroupIndex];
		int64 Running = 0;
		int64 RunningAllocs = 0;
		for (int32 Cursor = 0; Cursor < Deltas.Num(); )
		{
			const int32 SampleIndex = Deltas[Cursor].SampleIndex;
			while (Cursor < Deltas.Num() && Deltas[Cursor].SampleIndex == SampleIndex)
			{
				Running += Deltas[Cursor].Bytes;
				RunningAllocs += Deltas[Cursor].AllocCount;
				++Cursor;
			}
			if (SampleIndex < NumSamples && Running > static_cast<int64>(Peak.Bytes))
			{
				Peak.Bytes = static_cast<uint64>(Running);
				Peak.AllocCount = static_cast<uint64>(FMath::Max<int64>(RunningAllocs, 0));
				Peak.Time = Params.Times[SampleIndex];
			}
		}

		if (Peak.Bytes > 0) // a zero peak means never resident at a sample (freed between two)
		{
			Ranked.Add(GroupIndex);
		}
	}

	Ranked.Sort([&Peaks](int32 A, int32 B) { return Peaks[A].Bytes > Peaks[B].Bytes; });

	Out.GroupCount = Ranked.Num();
	if (Ranked.Num() > TopN)
	{
		Ranked.SetNum(TopN);
	}

	const int32 CellBudget = static_cast<int32>(FMath::Max<int64>(1, UE::InsightsMCP::MemoryDefaults::MaxSeriesCells / NumSamples)); // Only the groups that survive the SeriesTopN cut pay for a materialised curve.
	const int32 NumWithSeries = FMath::Min3(SeriesTopN, Ranked.Num(), CellBudget);

	Out.Groups.Reserve(Ranked.Num());
	for (int32 Rank = 0; Rank < Ranked.Num(); ++Rank)
	{
		const int32 GroupIndex = Ranked[Rank];
		FPackageMemoryGroupSeries& Series = Out.Groups.AddDefaulted_GetRef();
		Series.Name = GroupNames.IsValidIndex(GroupIndex) ? GroupNames[GroupIndex] : FString();
		Series.PeakBytes = Peaks[GroupIndex].Bytes;
		Series.PeakAllocCount = Peaks[GroupIndex].AllocCount;
		Series.PeakTime = Peaks[GroupIndex].Time;
		if (Rank >= NumWithSeries)
		{
			continue;
		}

		const TArray<FGroupDelta>& Deltas = GroupDeltas[GroupIndex];
		Series.Bytes.AddZeroed(NumSamples);
		Series.AllocCounts.AddZeroed(NumSamples);
		int64 Running = 0;
		int64 RunningAllocs = 0;
		int32 Cursor = 0;
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			while (Cursor < Deltas.Num() && Deltas[Cursor].SampleIndex <= SampleIndex)
			{
				Running += Deltas[Cursor].Bytes;
				RunningAllocs += Deltas[Cursor].AllocCount;
				++Cursor;
			}
			Series.Bytes[SampleIndex] = static_cast<uint64>(FMath::Max<int64>(Running, 0));
			Series.AllocCounts[SampleIndex] = static_cast<uint64>(FMath::Max<int64>(RunningAllocs, 0));
		}
		Series.bHasSeries = true;
	}

	if (Out.Groups.Num() > NumWithSeries)
	{
		const bool bCapped = NumWithSeries == CellBudget && CellBudget < SeriesTopN;
		Out.Warnings.Add(FString::Printf(
			TEXT("%d of %d groups are summary-only (peak bytes/time exact, no per-sample series); %s"),
			Out.Groups.Num() - NumWithSeries, Out.Groups.Num(),
			bCapped
				? TEXT("series_top_n was clamped to the emitted-point budget at this sample count -- use a coarser sample_step to expand more")
				: TEXT("raise series_top_n to expand them")));
	}

	Out.ElapsedSeconds = FPlatformTime::Seconds() - StartSeconds;
	Out.bSuccess = true;
	return Out;
}

// Sum a single package's serialized size the same way the GUI's per-package size does:
// header size plus each export's serial size.
static uint64 PackageSerializedSize(const TraceServices::FPackageInfo* Package)
{
	if (!Package)
	{
		return 0;
	}
	uint64 Size = Package->Summary.TotalHeaderSize;
	for (const TraceServices::FPackageExportInfo* Export : Package->Exports)
	{
		if (Export)
		{
			Size += Export->SerialSize;
		}
	}
	return Size;
}

FAssetLoadRequestResult FInsightsTraceSession::GetAssetLoadRequests(
	double StartTime, double EndTime, int32 TopN, const FString& SortBy,
	const FString& PackageNameFilter, int32 MaxPackagesPerRequest) const
{
	FAssetLoadRequestResult Out;

	if (!bAssetLoadingModeEnabled || !AnalysisSession.IsValid())
	{
		return Out;
	}

	const TraceServices::ILoadTimeProfilerProvider* Provider =
		TraceServices::ReadLoadTimeProfilerProvider(*AnalysisSession);
	if (!Provider)
	{
		return Out;
	}

	// Resolve the window. Negative bounds mean "open" (trace start / end). The provider's
	// CreateRequestsTable takes an inclusive [IntervalStart, IntervalEnd] range.
	const double Duration = SessionMetadata.TraceDurationSeconds;
	double Start = (StartTime < 0.0) ? 0.0 : StartTime;
	double End = (EndTime < 0.0) ? (Duration > 0.0 ? Duration : TNumericLimits<double>::Max()) : EndTime;
	if (End < Start)
	{
		Swap(Start, End);
	}

	// Reading the analysis session's tables requires holding the session read lock.
	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
	const double TraceEnd = AnalysisSession->GetDurationSeconds();

	TUniquePtr<TraceServices::ITable<TraceServices::FRequestsTableRow>> Table(
		Provider->CreateRequestsTable(Start, End));
	if (!Table.IsValid())
	{
		return Out;
	}

	TUniquePtr<TraceServices::ITableReader<TraceServices::FRequestsTableRow>> Reader(
		Table->CreateReader());
	if (!Reader.IsValid())
	{
		return Out;
	}

	const bool bFilterPackages = !PackageNameFilter.IsEmpty();

	for (; Reader->IsValid(); Reader->NextRow())
	{
		const TraceServices::FRequestsTableRow* Row = Reader->GetCurrentRow();
		if (!Row)
		{
			continue;
		}

		// When a package-name filter is set, keep the request only if at least one of its
		// packages matches; we also remember the matching packages for the detail list.
		// PackageCount/SerializedSize always reflect the full (unfiltered) request so the
		// caller can see "20 packages requested, 3 matched the filter".
		bool bAnyMatch = false;
		uint64 SizeSum = 0;       // over ALL packages
		FString FirstPackageName;
		TArray<FAssetLoadPackage> DetailPackages;

		const int32 NumPackages = Row->Packages.Num();
		for (int32 i = 0; i < NumPackages; ++i)
		{
			const TraceServices::FPackageInfo* Package = Row->Packages[i];
			if (!Package)
			{
				continue;
			}
			const uint64 PkgSize = PackageSerializedSize(Package);
			SizeSum += PkgSize;

			const FString PkgName = Package->Name ? FString(Package->Name) : FString();
			if (i == 0)
			{
				FirstPackageName = PkgName;
			}

			const bool bMatches = !bFilterPackages || PkgName.Contains(PackageNameFilter);
			if (bMatches)
			{
				bAnyMatch = true;
				if (MaxPackagesPerRequest > 0 && DetailPackages.Num() < MaxPackagesPerRequest)
				{
					FAssetLoadPackage LoadedPackage;
					LoadedPackage.Name = PkgName;
					LoadedPackage.SerializedSize = PkgSize;
					DetailPackages.Add(MoveTemp(LoadedPackage));
				}
			}
		}

		if (bFilterPackages && !bAnyMatch)
		{
			continue;
		}

		FAssetLoadRequest Req;
		Req.Id = Row->Id;
		Req.Name = Row->Name ? FString(Row->Name) : FString();
		Req.StartTime = Row->StartTime;
		// A request that never finished in the trace has no end time: the analyzer leaves it at infinity, or at the
		// largest double once another request began in the same group (LoadTimeTraceAnalysis.cpp), so the table's
		// duration is infinite, or finite but reaching far past the trace. The test is therefore that the end lies
		// within the trace, whose duration the analyzer extends to every request end it sees. An unterminated request
		// is reported as such, never with a number (inf is not JSON), and sorts after every finished request under
		// the duration sort.
		const double RequestEnd = Row->RequestInfo ? Row->RequestInfo->EndTime : Row->StartTime + Row->Duration;
		Req.bUnterminated = !FMath::IsFinite(RequestEnd) || RequestEnd < Row->StartTime || RequestEnd > TraceEnd;
		Req.Duration = Req.bUnterminated ? 0.0 : Row->Duration;
		Req.PackageCount = static_cast<uint32>(NumPackages);
		Req.SerializedSize = SizeSum;
		Req.FirstPackage = MoveTemp(FirstPackageName);
		Req.Packages = MoveTemp(DetailPackages);

		Out.Requests.Add(MoveTemp(Req));
	}

	Out.TotalMatched = Out.Requests.Num();

	// Sort: start_time ascending (chronological, default); others descending so a TopN cap
	// keeps the largest/longest rows.
	if (SortBy == TEXT("serialized_size"))
	{
		Out.Requests.Sort([](const FAssetLoadRequest& A, const FAssetLoadRequest& B)
		{
			return A.SerializedSize > B.SerializedSize;
		});
	}
	else if (SortBy == TEXT("duration"))
	{
		Out.Requests.Sort([](const FAssetLoadRequest& A, const FAssetLoadRequest& B)
		{
			if (A.bUnterminated != B.bUnterminated)
			{
				return !A.bUnterminated;
			}
			return A.Duration > B.Duration;
		});
	}
	else if (SortBy == TEXT("package_count"))
	{
		Out.Requests.Sort([](const FAssetLoadRequest& A, const FAssetLoadRequest& B)
		{
			return A.PackageCount > B.PackageCount;
		});
	}
	else // default: start_time ascending
	{
		Out.Requests.Sort([](const FAssetLoadRequest& A, const FAssetLoadRequest& B)
		{
			return A.StartTime < B.StartTime;
		});
	}

	if (TopN > 0 && Out.Requests.Num() > TopN)
	{
		Out.Requests.SetNum(TopN);
	}

	return Out;
}

FNetStatsResult FInsightsTraceSession::GetNetStats(int32 ConnectionIndex, const FString& Mode, int32 TopN) const
{
	FNetStatsResult Out;

	if (!bNetModeEnabled || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("net data not analyzed");
		return Out;
	}

	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::NetDefaults::TopResults;
	}

	// Default to outgoing: on a server that's the send-to-clients stream, usually the
	// bandwidth of interest. Only "incoming" flips it.
	const bool bIncoming = Mode.Equals(TEXT("incoming"), ESearchCase::IgnoreCase);
	const TraceServices::ENetProfilerConnectionMode ConnMode =
		bIncoming ? TraceServices::Incoming : TraceServices::Outgoing;
	Out.SelectedMode = bIncoming ? TEXT("incoming") : TEXT("outgoing");

	// All provider reads must happen under the session read scope.
	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);

	const TraceServices::INetProfilerProvider* Provider = TraceServices::ReadNetProfilerProvider(*AnalysisSession);
	if (!Provider || Provider->GetNetTraceVersion() == 0)
	{
		Out.ErrorMessage = TEXT("no net data");
		return Out;
	}
	Out.NetTraceVersion = Provider->GetNetTraceVersion();

	// Build EventTypeIndex -> resolved display name so aggregation rows can be labeled.
	TArray<FString> EventTypeNames;
	Provider->ReadEventTypes([&EventTypeNames, Provider](const TraceServices::FNetProfilerEventType* Types, uint64 Count)
	{
		EventTypeNames.SetNum(static_cast<int32>(Count));
		for (uint64 Index = 0; Index < Count; ++Index)
		{
			const TraceServices::FNetProfilerEventType& EventType = Types[Index];
			FString Name;
			Provider->ReadName(EventType.NameIndex, [&Name](const TraceServices::FNetProfilerName& InName)
			{
				Name = InName.Name ? FString(InName.Name) : FString();
			});
			const int32 EventTypeIndex = static_cast<int32>(EventType.EventTypeIndex);
			if (EventTypeNames.IsValidIndex(EventTypeIndex))
			{
				EventTypeNames[EventTypeIndex] = MoveTemp(Name);
			}
		}
	});

	auto ResolveEventName = [&EventTypeNames](uint32 EventTypeIndex) -> FString
	{
		const int32 Index = static_cast<int32>(EventTypeIndex);
		if (EventTypeNames.IsValidIndex(Index) && !EventTypeNames[Index].IsEmpty())
		{
			return EventTypeNames[Index];
		}
		return FString::Printf(TEXT("EventType_%u"), EventTypeIndex);
	};

	Provider->ReadGameInstances([&Out](const TraceServices::FNetProfilerGameInstance& GameInstance)
	{
		FNetGameInstanceInfo Info;
		Info.Index = GameInstance.GameInstanceIndex;
		Info.Name = GameInstance.InstanceName ? FString(GameInstance.InstanceName) : FString();
		Info.bIsServer = GameInstance.bIsServer;
		Info.bIsIrisReplication = GameInstance.bIsUsingIrisReplication;
		Out.GameInstances.Add(MoveTemp(Info));
	});

	// Connections are enumerated per game instance. Track the busiest connection in the
	// requested mode so a negative ConnectionIndex can auto-select it.
	int32 BestConnection = INDEX_NONE;
	uint32 BestConnectionPackets = 0;
	for (const FNetGameInstanceInfo& GameInstance : Out.GameInstances)
	{
		Provider->ReadConnections(GameInstance.Index, [&](const TraceServices::FNetProfilerConnection& Connection)
		{
			FNetConnectionInfo Info;
			Info.Index = Connection.ConnectionIndex;
			Info.GameInstanceIndex = Connection.GameInstanceIndex;
			Info.Name = Connection.Name ? FString(Connection.Name) : FString();
			Info.Address = Connection.AddressString ? FString(Connection.AddressString) : FString();
			Info.bHasIncoming = Connection.bHasIncomingData != 0;
			Info.bHasOutgoing = Connection.bHasOutgoingData != 0;
			Info.IncomingPacketCount = Provider->GetPacketCount(Connection.ConnectionIndex, TraceServices::Incoming);
			Info.OutgoingPacketCount = Provider->GetPacketCount(Connection.ConnectionIndex, TraceServices::Outgoing);

			const uint32 PacketsForMode = bIncoming ? Info.IncomingPacketCount : Info.OutgoingPacketCount;
			if (PacketsForMode > BestConnectionPackets)
			{
				BestConnectionPackets = PacketsForMode;
				BestConnection = static_cast<int32>(Connection.ConnectionIndex);
			}

			Out.Connections.Add(MoveTemp(Info));
		});
	}

	int32 TargetConnection = (ConnectionIndex < 0) ? BestConnection : ConnectionIndex;
	if (TargetConnection < 0)
	{
		// No packets on any connection in this mode -- still return topology.
		Out.bSuccess = true;
		return Out;
	}

	const uint32 TargetConnectionU = static_cast<uint32>(TargetConnection);
	const uint32 PacketCount = Provider->GetPacketCount(TargetConnectionU, ConnMode);
	Out.SelectedConnectionIndex = TargetConnectionU;
	if (PacketCount == 0)
	{
		Out.bSuccess = true;
		return Out;
	}

	Out.bHasSelection = true;
	Out.SelectedPacketCount = PacketCount;

	// Actual bytes on the wire: sum of per-packet socket sizes across the whole interval.
	Provider->EnumeratePackets(TargetConnectionU, ConnMode, 0, PacketCount - 1,
		[&Out](const TraceServices::FNetProfilerPacket& Packet)
		{
			Out.SelectedWireBytes += Packet.TotalPacketSizeInBytes;
		});

	// Per-event-type content aggregation over all packets. The [StartPos, EndPos) bit range
	// (0,0) is only consulted for a single-packet interval, so it is ignored here.
	TUniquePtr<TraceServices::ITable<TraceServices::FNetProfilerAggregatedStats>> Table(
		Provider->CreateAggregation(TargetConnectionU, ConnMode, 0, PacketCount - 1, 0, 0));

	if (Table.IsValid())
	{
		TUniquePtr<TraceServices::ITableReader<TraceServices::FNetProfilerAggregatedStats>> Reader(Table->CreateReader());
		for (; Reader->IsValid(); Reader->NextRow())
		{
			const TraceServices::FNetProfilerAggregatedStats* Row = Reader->GetCurrentRow();
			if (!Row)
			{
				continue;
			}
			FNetEventTypeStat Stat;
			Stat.Name = ResolveEventName(Row->EventTypeIndex);
			Stat.InstanceCount = Row->InstanceCount;
			Stat.TotalBits = Row->TotalInclusive;
			Stat.MaxBits = Row->MaxInclusive;
			Out.SelectedContentBits += Row->TotalInclusive;
			Out.TopEventTypes.Add(MoveTemp(Stat));
		}
	}

	Out.TopEventTypes.Sort([](const FNetEventTypeStat& A, const FNetEventTypeStat& B)
	{
		return A.TotalBits > B.TotalBits;
	});
	if (Out.TopEventTypes.Num() > TopN)
	{
		Out.TopEventTypes.SetNum(TopN);
	}

	Out.bSuccess = true;
	return Out;
}

static const TCHAR* NetDeliveryToString(TraceServices::ENetProfilerDeliveryStatus Status)
{
	switch (Status)
	{
	case TraceServices::ENetProfilerDeliveryStatus::Delivered: return TEXT("delivered");
	case TraceServices::ENetProfilerDeliveryStatus::Dropped:   return TEXT("dropped");
	default:                                                   return TEXT("unknown");
	}
}

FNetHitchesResult FInsightsTraceSession::GetNetHitches(const FString& Mode, double BinMs, int32 TopPacketsN, int32 TopWriteEventsN) const
{
	FNetHitchesResult Out;

	if (!bNetModeEnabled || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("net data not analyzed");
		return Out;
	}

	if (TopPacketsN <= 0)
	{
		TopPacketsN = UE::InsightsMCP::NetDefaults::TopSpikePackets;
	}
	if (TopWriteEventsN <= 0)
	{
		TopWriteEventsN = UE::InsightsMCP::NetDefaults::TopWriteEvents;
	}
	if (BinMs <= 0.0)
	{
		BinMs = UE::InsightsMCP::NetDefaults::HitchBinMs;
	}
	const double BinSeconds = BinMs / 1000.0;
	Out.BinMs = BinMs;

	const bool bIncoming = Mode.Equals(TEXT("incoming"), ESearchCase::IgnoreCase);
	const TraceServices::ENetProfilerConnectionMode ConnMode = bIncoming ? TraceServices::Incoming : TraceServices::Outgoing;
	Out.Mode = bIncoming ? TEXT("incoming") : TEXT("outgoing");

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);

	const TraceServices::INetProfilerProvider* Provider = TraceServices::ReadNetProfilerProvider(*AnalysisSession);
	if (!Provider || Provider->GetNetTraceVersion() == 0)
	{
		Out.ErrorMessage = TEXT("no net data");
		return Out;
	}
	Out.NetTraceVersion = Provider->GetNetTraceVersion();

	// EventTypeIndex -> name, for labeling the biggest-write events.
	TArray<FString> EventTypeNames;
	Provider->ReadEventTypes([&EventTypeNames, Provider](const TraceServices::FNetProfilerEventType* Types, uint64 Count)
	{
		EventTypeNames.SetNum(static_cast<int32>(Count));
		for (uint64 Index = 0; Index < Count; ++Index)
		{
			const TraceServices::FNetProfilerEventType& EventType = Types[Index];
			FString Name;
			Provider->ReadName(EventType.NameIndex, [&Name](const TraceServices::FNetProfilerName& InName)
			{
				Name = InName.Name ? FString(InName.Name) : FString();
			});
			const int32 EventTypeIndex = static_cast<int32>(EventType.EventTypeIndex);
			if (EventTypeNames.IsValidIndex(EventTypeIndex))
			{
				EventTypeNames[EventTypeIndex] = MoveTemp(Name);
			}
		}
	});
	auto ResolveEventName = [&EventTypeNames](uint32 EventTypeIndex) -> FString
	{
		const int32 Index = static_cast<int32>(EventTypeIndex);
		if (EventTypeNames.IsValidIndex(Index) && !EventTypeNames[Index].IsEmpty())
		{
			return EventTypeNames[Index];
		}
		return FString::Printf(TEXT("EventType_%u"), EventTypeIndex);
	};

	struct FConnectionRef { uint32 Index = 0; uint32 GameInstance = 0; FString Name; FString Address; };
	TArray<FConnectionRef> ConnRefs;
	TArray<uint32> GameInstanceIndices;
	Provider->ReadGameInstances([&GameInstanceIndices](const TraceServices::FNetProfilerGameInstance& GameInstance)
	{
		GameInstanceIndices.Add(GameInstance.GameInstanceIndex);
	});
	for (uint32 GameInstanceIndex : GameInstanceIndices)
	{
		Provider->ReadConnections(GameInstanceIndex, [&ConnRefs](const TraceServices::FNetProfilerConnection& Connection)
		{
			FConnectionRef Ref;
			Ref.Index = Connection.ConnectionIndex;
			Ref.GameInstance = Connection.GameInstanceIndex;
			Ref.Name = Connection.Name ? FString(Connection.Name) : FString();
			Ref.Address = Connection.AddressString ? FString(Connection.AddressString) : FString();
			ConnRefs.Add(MoveTemp(Ref));
		});
	}

	for (const FConnectionRef& ConnRef : ConnRefs)
	{
		const uint32 PacketCount = Provider->GetPacketCount(ConnRef.Index, ConnMode);
		if (PacketCount == 0)
		{
			continue;
		}

		FNetConnectionHitches ConnectionHitches;
		ConnectionHitches.ConnectionIndex = ConnRef.Index;
		ConnectionHitches.GameInstanceIndex = ConnRef.GameInstance;
		ConnectionHitches.Name = ConnRef.Name;
		ConnectionHitches.Address = ConnRef.Address;
		ConnectionHitches.PacketCount = PacketCount;

		// Enumerate packets once, capturing what we need for distribution, spikes, windows, drops.
		struct FPacketSample
		{
			double Time = 0.0;
			uint32 Sequence = 0;
			uint32 Bytes = 0;
			uint32 Bits = 0;
			TraceServices::ENetProfilerDeliveryStatus Delivery = TraceServices::ENetProfilerDeliveryStatus::Unknown;
		};
		TArray<FPacketSample> Packets;
		Packets.Reserve(PacketCount);
		uint64 WireSum = 0;
		uint32 Dropped = 0;
		uint32 Unknown = 0;
		double MinTime = TNumericLimits<double>::Max();

		Provider->EnumeratePackets(ConnRef.Index, ConnMode, 0, PacketCount - 1,
			[&](const TraceServices::FNetProfilerPacket& Packet)
			{
				FPacketSample PacketSample;
				PacketSample.Time = Packet.TimeStamp;
				PacketSample.Sequence = Packet.SequenceNumber;
				PacketSample.Bytes = Packet.TotalPacketSizeInBytes;
				PacketSample.Bits = Packet.ContentSizeInBits;
				PacketSample.Delivery = Packet.DeliveryStatus;
				WireSum += Packet.TotalPacketSizeInBytes;
				if (Packet.DeliveryStatus == TraceServices::ENetProfilerDeliveryStatus::Dropped)
				{
					++Dropped;
				}
				else if (Packet.DeliveryStatus == TraceServices::ENetProfilerDeliveryStatus::Unknown)
				{
					++Unknown;
				}
				MinTime = FMath::Min(MinTime, Packet.TimeStamp);
				Packets.Add(PacketSample);
			});

		ConnectionHitches.WireBytes = WireSum;
		ConnectionHitches.DroppedCount = Dropped;
		ConnectionHitches.UnknownCount = Unknown;
		ConnectionHitches.AvgBytes = Packets.Num() > 0 ? static_cast<double>(WireSum) / Packets.Num() : 0.0;

		TArray<uint32> Sizes;
		Sizes.Reserve(Packets.Num());
		for (const FPacketSample& PacketSample : Packets)
		{
			Sizes.Add(PacketSample.Bytes);
		}
		Sizes.Sort();
		auto Percentile = [&Sizes](double Percent) -> uint32
		{
			if (Sizes.Num() == 0)
			{
				return 0;
			}
			const int32 Idx = FMath::Clamp(static_cast<int32>(FMath::FloorToInt(Percent / 100.0 * (Sizes.Num() - 1))), 0, Sizes.Num() - 1);
			return Sizes[Idx];
		};
		ConnectionHitches.P50Bytes = Percentile(50.0);
		ConnectionHitches.P95Bytes = Percentile(95.0);
		ConnectionHitches.P99Bytes = Percentile(99.0);
		ConnectionHitches.MaxBytes = Sizes.Num() > 0 ? Sizes.Last() : 0;

		TArray<FPacketSample> ByBytes = Packets;
		ByBytes.Sort([](const FPacketSample& A, const FPacketSample& B) { return A.Bytes > B.Bytes; });
		const int32 NumSpikes = FMath::Min(TopPacketsN, ByBytes.Num());
		for (int32 i = 0; i < NumSpikes; ++i)
		{
			const FPacketSample& PacketSample = ByBytes[i];
			FNetPacketSpike Spike;
			Spike.Time = PacketSample.Time;
			Spike.Sequence = PacketSample.Sequence;
			Spike.WireBytes = PacketSample.Bytes;
			Spike.ContentBits = PacketSample.Bits;
			Spike.Delivery = NetDeliveryToString(PacketSample.Delivery);
			ConnectionHitches.TopPackets.Add(MoveTemp(Spike));
		}

		if (Packets.Num() > 0 && MinTime < TNumericLimits<double>::Max())
		{
			TMap<int64, FNetBandwidthWindow> Bins;
			for (const FPacketSample& PacketSample : Packets)
			{
				const int64 BinIndex = static_cast<int64>(FMath::FloorToDouble((PacketSample.Time - MinTime) / BinSeconds));
				FNetBandwidthWindow& Window = Bins.FindOrAdd(BinIndex);
				Window.StartTime = MinTime + BinIndex * BinSeconds;
				Window.EndTime = Window.StartTime + BinSeconds;
				Window.Bytes += PacketSample.Bytes;
				++Window.PacketCount;
			}
			TArray<FNetBandwidthWindow> Windows;
			Bins.GenerateValueArray(Windows);
			for (FNetBandwidthWindow& Window : Windows)
			{
				Window.BytesPerSec = Window.Bytes / BinSeconds;
			}
			Windows.Sort([](const FNetBandwidthWindow& A, const FNetBandwidthWindow& B) { return A.Bytes > B.Bytes; });
			const int32 NumWindows = FMath::Min(UE::InsightsMCP::NetDefaults::TopPeakWindows, Windows.Num());
			for (int32 i = 0; i < NumWindows; ++i)
			{
				ConnectionHitches.PeakWindows.Add(Windows[i]);
			}
		}

		// Event types responsible for the biggest single writes (peak max_bits).
		TUniquePtr<TraceServices::ITable<TraceServices::FNetProfilerAggregatedStats>> Table(
			Provider->CreateAggregation(ConnRef.Index, ConnMode, 0, PacketCount - 1, 0, 0));
		if (Table.IsValid())
		{
			TArray<FNetEventTypeStat> WriteEvents;
			TUniquePtr<TraceServices::ITableReader<TraceServices::FNetProfilerAggregatedStats>> Reader(Table->CreateReader());
			for (; Reader->IsValid(); Reader->NextRow())
			{
				const TraceServices::FNetProfilerAggregatedStats* Row = Reader->GetCurrentRow();
				if (!Row)
				{
					continue;
				}
				FNetEventTypeStat Stat;
				Stat.Name = ResolveEventName(Row->EventTypeIndex);
				Stat.InstanceCount = Row->InstanceCount;
				Stat.TotalBits = Row->TotalInclusive;
				Stat.MaxBits = Row->MaxInclusive;
				WriteEvents.Add(MoveTemp(Stat));
			}
			WriteEvents.Sort([](const FNetEventTypeStat& A, const FNetEventTypeStat& B) { return A.MaxBits > B.MaxBits; });
			if (WriteEvents.Num() > TopWriteEventsN)
			{
				WriteEvents.SetNum(TopWriteEventsN);
			}
			ConnectionHitches.TopWriteEvents = MoveTemp(WriteEvents);
		}

		Out.Connections.Add(MoveTemp(ConnectionHitches));
	}

	// Rank connections by peak packet size (biggest spike first).
	Out.Connections.Sort([](const FNetConnectionHitches& A, const FNetConnectionHitches& B) { return A.MaxBytes > B.MaxBytes; });

	Out.bSuccess = true;
	return Out;
}

FNetObjectCostsResult FInsightsTraceSession::GetNetObjectCosts(int32 ConnectionIndex, const FString& Mode, int32 TopN) const
{
	FNetObjectCostsResult Out;

	if (!bNetModeEnabled || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("net data not analyzed");
		return Out;
	}
	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::NetDefaults::TopResults;
	}

	const bool bIncoming = Mode.Equals(TEXT("incoming"), ESearchCase::IgnoreCase);
	const TraceServices::ENetProfilerConnectionMode ConnMode = bIncoming ? TraceServices::Incoming : TraceServices::Outgoing;
	Out.Mode = bIncoming ? TEXT("incoming") : TEXT("outgoing");

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);

	const TraceServices::INetProfilerProvider* Provider = TraceServices::ReadNetProfilerProvider(*AnalysisSession);
	if (!Provider || Provider->GetNetTraceVersion() == 0)
	{
		Out.ErrorMessage = TEXT("no net data");
		return Out;
	}
	Out.NetTraceVersion = Provider->GetNetTraceVersion();

	// Resolve the target connection (busiest in mode when negative).
	int32 TargetConnection = ConnectionIndex;
	if (TargetConnection < 0)
	{
		int32 BestConnection = INDEX_NONE;
		uint32 BestPackets = 0;
		TArray<uint32> GameInstanceIndices;
		Provider->ReadGameInstances([&GameInstanceIndices](const TraceServices::FNetProfilerGameInstance& GameInstance)
		{
			GameInstanceIndices.Add(GameInstance.GameInstanceIndex);
		});
		for (uint32 GameInstanceIndex : GameInstanceIndices)
		{
			Provider->ReadConnections(GameInstanceIndex, [&](const TraceServices::FNetProfilerConnection& Connection)
			{
				const uint32 Packets = Provider->GetPacketCount(Connection.ConnectionIndex, ConnMode);
				if (Packets > BestPackets)
				{
					BestPackets = Packets;
					BestConnection = static_cast<int32>(Connection.ConnectionIndex);
				}
			});
		}
		TargetConnection = BestConnection;
	}
	if (TargetConnection < 0)
	{
		Out.ErrorMessage = TEXT("no connection with packets in this mode");
		return Out;
	}

	const uint32 TargetConnectionU = static_cast<uint32>(TargetConnection);
	const uint32 PacketCount = Provider->GetPacketCount(TargetConnectionU, ConnMode);
	Out.ConnectionIndex = TargetConnectionU;
	Out.PacketCount = PacketCount;
	if (PacketCount == 0)
	{
		Out.bSuccess = true;
		return Out;
	}

	// Per-class replication counters over all packets. WriteBits here includes bytes the class
	// sent via the HugeObjectState path, so it is the "counter" a reassembled huge object matches.
	TUniquePtr<TraceServices::ITable<TraceServices::FNetProfilerAggregatedTypeStats>> Table(
		Provider->CreateTypeStatsAggregation(TargetConnectionU, ConnMode, 0, PacketCount - 1));
	if (Table.IsValid())
	{
		TUniquePtr<TraceServices::ITableReader<TraceServices::FNetProfilerAggregatedTypeStats>> Reader(Table->CreateReader());
		for (; Reader->IsValid(); Reader->NextRow())
		{
			const TraceServices::FNetProfilerAggregatedTypeStats* Row = Reader->GetCurrentRow();
			if (!Row)
			{
				continue;
			}
			FNetTypeStat Stat;
			Provider->ReadName(Row->TypeNameIndex, [&Stat](const TraceServices::FNetProfilerName& InName)
			{
				Stat.Name = InName.Name ? FString(InName.Name) : FString();
			});
			Stat.PollCount = Row->PollCount;
			Stat.WriteCount = Row->WriteCount;
			Stat.WriteBits = Row->WriteBits;
			Stat.WriteWasteBits = Row->WriteWasteBits;
			Out.Types.Add(MoveTemp(Stat));
		}
	}

	Out.Types.Sort([](const FNetTypeStat& A, const FNetTypeStat& B) { return A.WriteBits > B.WriteBits; });
	if (Out.Types.Num() > TopN)
	{
		Out.Types.SetNum(TopN);
	}

	Out.bSuccess = true;
	return Out;
}

FNetHugeObjectsResult FInsightsTraceSession::GetNetHugeObjects(int32 ConnectionIndex, const FString& Mode, int32 TopN) const
{
	FNetHugeObjectsResult Out;

	if (!bNetModeEnabled || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("net data not analyzed");
		return Out;
	}
	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::NetDefaults::TopResults;
	}

	const bool bIncoming = Mode.Equals(TEXT("incoming"), ESearchCase::IgnoreCase);
	const TraceServices::ENetProfilerConnectionMode ConnMode = bIncoming ? TraceServices::Incoming : TraceServices::Outgoing;
	Out.Mode = bIncoming ? TEXT("incoming") : TEXT("outgoing");

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);

	const TraceServices::INetProfilerProvider* Provider = TraceServices::ReadNetProfilerProvider(*AnalysisSession);
	if (!Provider || Provider->GetNetTraceVersion() == 0)
	{
		Out.ErrorMessage = TEXT("no net data");
		return Out;
	}
	Out.NetTraceVersion = Provider->GetNetTraceVersion();

	// EventTypeIndex -> name, and the set of event-type indices named "HugeObjectState".
	TArray<FString> EventTypeNames;
	TSet<uint32> HugeTypeIndices;
	Provider->ReadEventTypes([&EventTypeNames, &HugeTypeIndices, Provider](const TraceServices::FNetProfilerEventType* Types, uint64 Count)
	{
		EventTypeNames.SetNum(static_cast<int32>(Count));
		for (uint64 Index = 0; Index < Count; ++Index)
		{
			const TraceServices::FNetProfilerEventType& EventType = Types[Index];
			FString Name;
			Provider->ReadName(EventType.NameIndex, [&Name](const TraceServices::FNetProfilerName& InName)
			{
				Name = InName.Name ? FString(InName.Name) : FString();
			});
			const int32 EventTypeIndex = static_cast<int32>(EventType.EventTypeIndex);
			if (EventTypeNames.IsValidIndex(EventTypeIndex))
			{
				if (Name == TEXT("HugeObjectState"))
				{
					HugeTypeIndices.Add(EventType.EventTypeIndex);
				}
				EventTypeNames[EventTypeIndex] = MoveTemp(Name);
			}
		}
	});

	// Resolve the target connection and its game instance (busiest in mode when negative).
	int32 TargetConnection = ConnectionIndex;
	uint32 TargetGameInstance = 0;
	bool bFoundConnection = false;
	{
		int32 BestConnection = INDEX_NONE;
		uint32 BestPackets = 0;
		TArray<uint32> GameInstanceIndices;
		Provider->ReadGameInstances([&GameInstanceIndices](const TraceServices::FNetProfilerGameInstance& GameInstance)
		{
			GameInstanceIndices.Add(GameInstance.GameInstanceIndex);
		});
		for (uint32 GameInstanceIndex : GameInstanceIndices)
		{
			Provider->ReadConnections(GameInstanceIndex, [&](const TraceServices::FNetProfilerConnection& Connection)
			{
				if (ConnectionIndex >= 0)
				{
					if (static_cast<int32>(Connection.ConnectionIndex) == ConnectionIndex)
					{
						TargetGameInstance = Connection.GameInstanceIndex;
						bFoundConnection = true;
					}
				}
				else
				{
					const uint32 Packets = Provider->GetPacketCount(Connection.ConnectionIndex, ConnMode);
					if (Packets > BestPackets)
					{
						BestPackets = Packets;
						BestConnection = static_cast<int32>(Connection.ConnectionIndex);
						TargetGameInstance = Connection.GameInstanceIndex;
						bFoundConnection = true;
					}
				}
			});
		}
		if (ConnectionIndex < 0)
		{
			TargetConnection = BestConnection;
		}
	}
	if (TargetConnection < 0 || !bFoundConnection)
	{
		Out.ErrorMessage = TEXT("no connection with packets in this mode");
		return Out;
	}

	const uint32 TargetConnectionU = static_cast<uint32>(TargetConnection);
	const uint32 PacketCount = Provider->GetPacketCount(TargetConnectionU, ConnMode);
	Out.ConnectionIndex = TargetConnectionU;
	Out.PacketCount = PacketCount;
	if (PacketCount == 0)
	{
		Out.bSuccess = true;
		return Out;
	}

	// Cache: ObjectInstanceIndex -> resolved {name, NetObjectId}.
	struct FObjectInfo { FString Name; uint64 NetId = 0; };
	TMap<uint32, FObjectInfo> ObjectCache;
	auto ResolveObject = [&](uint32 ObjectInstanceIndex) -> const FObjectInfo&
	{
		if (const FObjectInfo* Cached = ObjectCache.Find(ObjectInstanceIndex))
		{
			return *Cached;
		}
		FObjectInfo Info;
		Provider->ReadObject(TargetGameInstance, ObjectInstanceIndex, [&Info, Provider](const TraceServices::FNetProfilerObjectInstance& Object)
		{
			Info.NetId = Object.NetObjectId;
			Provider->ReadName(Object.NameIndex, [&Info](const TraceServices::FNetProfilerName& InName)
			{
				Info.Name = InName.Name ? FString(InName.Name) : FString();
			});
		});
		if (Info.Name.IsEmpty())
		{
			Info.Name = FString::Printf(TEXT("Object_%u"), ObjectInstanceIndex);
		}
		return ObjectCache.Add(ObjectInstanceIndex, MoveTemp(Info));
	};

	// Aggregation keyed by object class name.
	struct FObjectAggregate { uint64 Count = 0; uint64 Bits = 0; uint32 MaxBits = 0; TSet<uint64> NetIds; };
	TMap<FString, FObjectAggregate> ByObject;

	struct FContentEvent { uint32 StartPos = 0; uint32 EndPos = 0; uint32 TypeIndex = 0; uint32 ObjectIndex = 0; };
	TArray<FContentEvent> Events;

	for (uint32 PacketIndex = 0; PacketIndex < PacketCount; ++PacketIndex)
	{
		Events.Reset();
		Provider->EnumeratePacketContentEventsByPosition(TargetConnectionU, ConnMode, PacketIndex, 0, MAX_uint32,
			[&Events](const TraceServices::FNetProfilerContentEvent& Event)
			{
				FContentEvent ContentEvent;
				ContentEvent.StartPos = static_cast<uint32>(Event.StartPos);
				ContentEvent.EndPos = static_cast<uint32>(Event.EndPos);
				ContentEvent.TypeIndex = Event.EventTypeIndex;
				ContentEvent.ObjectIndex = Event.ObjectInstanceIndex;
				Events.Add(ContentEvent);
			});

		for (const FContentEvent& HugeEvent : Events)
		{
			if (!HugeTypeIndices.Contains(HugeEvent.TypeIndex))
			{
				continue;
			}
			const uint32 HugeBits = (HugeEvent.EndPos > HugeEvent.StartPos) ? (HugeEvent.EndPos - HugeEvent.StartPos) : 0;
			Out.TotalHugeEvents++;
			Out.TotalHugeBits += HugeBits;

			// Find the innermost enclosing event that carries an object instance.
			const FContentEvent* BestOwner = nullptr;
			uint32 BestSpan = MAX_uint32;
			for (const FContentEvent& ContentEvent : Events)
			{
				if (ContentEvent.ObjectIndex == 0)
				{
					continue;
				}
				if (ContentEvent.StartPos <= HugeEvent.StartPos && ContentEvent.EndPos >= HugeEvent.EndPos)
				{
					const uint32 Span = ContentEvent.EndPos - ContentEvent.StartPos;
					if (Span < BestSpan)
					{
						BestSpan = Span;
						BestOwner = &ContentEvent;
					}
				}
			}

			if (!BestOwner)
			{
				Out.UnattributedHugeEvents++;
				continue;
			}

			const FObjectInfo& Info = ResolveObject(BestOwner->ObjectIndex);
			FObjectAggregate& Agg = ByObject.FindOrAdd(Info.Name);
			Agg.Count++;
			Agg.Bits += HugeBits;
			Agg.MaxBits = FMath::Max(Agg.MaxBits, HugeBits);
			Agg.NetIds.Add(Info.NetId);
		}
	}

	Out.Objects.Reserve(ByObject.Num());
	for (TPair<FString, FObjectAggregate>& ObjectEntry : ByObject)
	{
		FNetHugeObjectStat Stat;
		Stat.Name = ObjectEntry.Key;
		Stat.HugeEventCount = ObjectEntry.Value.Count;
		Stat.HugeBits = ObjectEntry.Value.Bits;
		Stat.MaxBits = ObjectEntry.Value.MaxBits;
		Stat.DistinctNetIds = ObjectEntry.Value.NetIds.Num();
		int32 SampleCount = 0;
		for (uint64 NetId : ObjectEntry.Value.NetIds)
		{
			if (SampleCount++ >= UE::InsightsMCP::NetDefaults::SampleNetIds)
			{
				break;
			}
			Stat.SampleNetIds.Add(NetId);
		}
		Out.Objects.Add(MoveTemp(Stat));
	}
	Out.Objects.Sort([](const FNetHugeObjectStat& A, const FNetHugeObjectStat& B) { return A.HugeBits > B.HugeBits; });
	if (Out.Objects.Num() > TopN)
	{
		Out.Objects.SetNum(TopN);
	}

	Out.bSuccess = true;
	return Out;
}

FNetHugeBreakdownResult FInsightsTraceSession::GetNetHugeObjectBreakdown(int32 ConnectionIndex, const FString& Mode, int32 TopTypesN, int32 TopComponentsN, int32 Depth) const
{
	FNetHugeBreakdownResult Out;

	if (!bNetModeEnabled || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("net data not analyzed");
		return Out;
	}
	if (TopTypesN <= 0)
	{
		TopTypesN = UE::InsightsMCP::NetDefaults::TopResults;
	}
	if (TopComponentsN <= 0)
	{
		TopComponentsN = UE::InsightsMCP::NetDefaults::TopComponents;
	}
	if (Depth < 1)
	{
		Depth = 1;
	}

	const bool bIncoming = Mode.Equals(TEXT("incoming"), ESearchCase::IgnoreCase);
	const TraceServices::ENetProfilerConnectionMode ConnMode = bIncoming ? TraceServices::Incoming : TraceServices::Outgoing;
	Out.Mode = bIncoming ? TEXT("incoming") : TEXT("outgoing");

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);

	const TraceServices::INetProfilerProvider* Provider = TraceServices::ReadNetProfilerProvider(*AnalysisSession);
	if (!Provider || Provider->GetNetTraceVersion() == 0)
	{
		Out.ErrorMessage = TEXT("no net data");
		return Out;
	}
	Out.NetTraceVersion = Provider->GetNetTraceVersion();

	// EventTypeIndex -> name, plus the set of "HugeObjectState" type indices.
	TArray<FString> EventTypeNames;
	TSet<uint32> HugeTypeIndices;
	Provider->ReadEventTypes([&EventTypeNames, &HugeTypeIndices, Provider](const TraceServices::FNetProfilerEventType* Types, uint64 Count)
	{
		EventTypeNames.SetNum(static_cast<int32>(Count));
		for (uint64 Index = 0; Index < Count; ++Index)
		{
			const TraceServices::FNetProfilerEventType& EventType = Types[Index];
			FString Name;
			Provider->ReadName(EventType.NameIndex, [&Name](const TraceServices::FNetProfilerName& InName)
			{
				Name = InName.Name ? FString(InName.Name) : FString();
			});
			const int32 EventTypeIndex = static_cast<int32>(EventType.EventTypeIndex);
			if (EventTypeNames.IsValidIndex(EventTypeIndex))
			{
				if (Name == TEXT("HugeObjectState"))
				{
					HugeTypeIndices.Add(EventType.EventTypeIndex);
				}
				EventTypeNames[EventTypeIndex] = MoveTemp(Name);
			}
		}
	});
	auto ResolveTypeName = [&EventTypeNames](uint32 TypeIndex) -> FString
	{
		const int32 Index = static_cast<int32>(TypeIndex);
		if (EventTypeNames.IsValidIndex(Index) && !EventTypeNames[Index].IsEmpty())
		{
			return EventTypeNames[Index];
		}
		return FString::Printf(TEXT("EventType_%u"), TypeIndex);
	};

	int32 TargetConnection = ConnectionIndex;
	uint32 TargetGameInstance = 0;
	bool bFoundConnection = false;
	{
		int32 BestConnection = INDEX_NONE;
		uint32 BestPackets = 0;
		TArray<uint32> GameInstanceIndices;
		Provider->ReadGameInstances([&GameInstanceIndices](const TraceServices::FNetProfilerGameInstance& GameInstance)
		{
			GameInstanceIndices.Add(GameInstance.GameInstanceIndex);
		});
		for (uint32 GameInstanceIndex : GameInstanceIndices)
		{
			Provider->ReadConnections(GameInstanceIndex, [&](const TraceServices::FNetProfilerConnection& Connection)
			{
				if (ConnectionIndex >= 0)
				{
					if (static_cast<int32>(Connection.ConnectionIndex) == ConnectionIndex)
					{
						TargetGameInstance = Connection.GameInstanceIndex;
						bFoundConnection = true;
					}
				}
				else
				{
					const uint32 Packets = Provider->GetPacketCount(Connection.ConnectionIndex, ConnMode);
					if (Packets > BestPackets)
					{
						BestPackets = Packets;
						BestConnection = static_cast<int32>(Connection.ConnectionIndex);
						TargetGameInstance = Connection.GameInstanceIndex;
						bFoundConnection = true;
					}
				}
			});
		}
		if (ConnectionIndex < 0)
		{
			TargetConnection = BestConnection;
		}
	}
	if (TargetConnection < 0 || !bFoundConnection)
	{
		Out.ErrorMessage = TEXT("no connection with packets in this mode");
		return Out;
	}

	const uint32 TargetConnectionU = static_cast<uint32>(TargetConnection);
	const uint32 PacketCount = Provider->GetPacketCount(TargetConnectionU, ConnMode);
	Out.ConnectionIndex = TargetConnectionU;
	Out.PacketCount = PacketCount;
	if (PacketCount == 0)
	{
		Out.bSuccess = true;
		return Out;
	}

	// ObjectInstanceIndex -> object class name.
	TMap<uint32, FString> ObjectNameCache;
	auto ResolveObjectName = [&](uint32 ObjectInstanceIndex) -> const FString&
	{
		if (const FString* Cached = ObjectNameCache.Find(ObjectInstanceIndex))
		{
			return *Cached;
		}
		FString Name;
		Provider->ReadObject(TargetGameInstance, ObjectInstanceIndex, [&Name, Provider](const TraceServices::FNetProfilerObjectInstance& Object)
		{
			Provider->ReadName(Object.NameIndex, [&Name](const TraceServices::FNetProfilerName& InName)
			{
				Name = InName.Name ? FString(InName.Name) : FString();
			});
		});
		if (Name.IsEmpty())
		{
			Name = FString::Printf(TEXT("Object_%u"), ObjectInstanceIndex);
		}
		return ObjectNameCache.Add(ObjectInstanceIndex, MoveTemp(Name));
	};

	struct FComponentAggregate { uint64 Bits = 0; uint64 Count = 0; };
	struct FTypeAggregate { uint64 InstanceCount = 0; uint64 TotalBits = 0; TMap<FString, FComponentAggregate> Components; };
	TMap<FString, FTypeAggregate> ByType;

	struct FContentEvent { uint32 Start = 0; uint32 End = 0; uint32 TypeIndex = 0; uint32 ObjectIndex = 0; uint8 Level = 0; };
	TArray<FContentEvent> Events;

	for (uint32 PacketIndex = 0; PacketIndex < PacketCount; ++PacketIndex)
	{
		Events.Reset();
		Provider->EnumeratePacketContentEventsByPosition(TargetConnectionU, ConnMode, PacketIndex, 0, MAX_uint32,
			[&Events](const TraceServices::FNetProfilerContentEvent& Event)
			{
				FContentEvent ContentEvent;
				ContentEvent.Start = static_cast<uint32>(Event.StartPos);
				ContentEvent.End = static_cast<uint32>(Event.EndPos);
				ContentEvent.TypeIndex = Event.EventTypeIndex;
				ContentEvent.ObjectIndex = Event.ObjectInstanceIndex;
				ContentEvent.Level = static_cast<uint8>(Event.Level);
				Events.Add(ContentEvent);
			});

		for (const FContentEvent& HugeEvent : Events)
		{
			if (!HugeTypeIndices.Contains(HugeEvent.TypeIndex))
			{
				continue;
			}

			// Inner object = the ObjectInstance-carrying event nested in HugeEvent at the shallowest level
			// (the reassembled huge object wraps its object; fragment huges have no such child).
			const FContentEvent* Object = nullptr;
			for (const FContentEvent& ContentEvent : Events)
			{
				if (ContentEvent.ObjectIndex == 0)
				{
					continue;
				}
				if (ContentEvent.Start >= HugeEvent.Start && ContentEvent.End <= HugeEvent.End && &ContentEvent != &HugeEvent)
				{
					if (!Object || ContentEvent.Level < Object->Level)
					{
						Object = &ContentEvent;
					}
				}
			}
			if (!Object)
			{
				continue; // fragment huge; no inner structure to break down
			}

			Out.LogicalHugeObjects++;
			const FString& TypeName = ResolveObjectName(Object->ObjectIndex);
			FTypeAggregate& TypeAgg = ByType.FindOrAdd(TypeName);
			TypeAgg.InstanceCount++;
			TypeAgg.TotalBits += (Object->End > Object->Start) ? (Object->End - Object->Start) : 0;

			// Aggregate descendants at object.Level + Depth (Depth 1 = components, 2 = properties).
			const uint8 ChildLevel = static_cast<uint8>(Object->Level + Depth);
			for (const FContentEvent& ChildEvent : Events)
			{
				if (ChildEvent.Level != ChildLevel)
				{
					continue;
				}
				if (ChildEvent.Start >= Object->Start && ChildEvent.End <= Object->End && &ChildEvent != Object)
				{
					FComponentAggregate& Comp = TypeAgg.Components.FindOrAdd(ResolveTypeName(ChildEvent.TypeIndex));
					Comp.Bits += (ChildEvent.End > ChildEvent.Start) ? (ChildEvent.End - ChildEvent.Start) : 0;
					Comp.Count++;
				}
			}
		}
	}

	Out.Types.Reserve(ByType.Num());
	for (TPair<FString, FTypeAggregate>& TypeEntry : ByType)
	{
		FNetHugeTypeBreakdown TypeBreakdown;
		TypeBreakdown.ObjectName = TypeEntry.Key;
		TypeBreakdown.HugeInstanceCount = TypeEntry.Value.InstanceCount;
		TypeBreakdown.TotalBits = TypeEntry.Value.TotalBits;
		for (TPair<FString, FComponentAggregate>& ComponentEntry : TypeEntry.Value.Components)
		{
			FNetHugeComponentStat ComponentStat;
			ComponentStat.Name = ComponentEntry.Key;
			ComponentStat.Bits = ComponentEntry.Value.Bits;
			ComponentStat.Count = ComponentEntry.Value.Count;
			TypeBreakdown.Components.Add(MoveTemp(ComponentStat));
		}
		TypeBreakdown.Components.Sort([](const FNetHugeComponentStat& A, const FNetHugeComponentStat& B) { return A.Bits > B.Bits; });
		if (TypeBreakdown.Components.Num() > TopComponentsN)
		{
			TypeBreakdown.Components.SetNum(TopComponentsN);
		}
		Out.Types.Add(MoveTemp(TypeBreakdown));
	}
	Out.Types.Sort([](const FNetHugeTypeBreakdown& A, const FNetHugeTypeBreakdown& B) { return A.TotalBits > B.TotalBits; });
	if (Out.Types.Num() > TopTypesN)
	{
		Out.Types.SetNum(TopTypesN);
	}

	Out.bSuccess = true;
	return Out;
}

FNetEventTimelineResult FInsightsTraceSession::GetNetEventTimeline(int32 ConnectionIndex, const FString& Mode, const FString& Filter, double BinSeconds, int32 TopTypesN) const
{
	FNetEventTimelineResult Out;

	if (!bNetModeEnabled || !AnalysisSession.IsValid())
	{
		Out.ErrorMessage = TEXT("net data not analyzed");
		return Out;
	}
	if (BinSeconds <= 0.0)
	{
		BinSeconds = UE::InsightsMCP::NetDefaults::TimelineBinSeconds;
	}
	if (TopTypesN <= 0)
	{
		TopTypesN = UE::InsightsMCP::NetDefaults::TopResults;
	}
	Out.Filter = Filter;
	Out.BinSeconds = BinSeconds;

	const bool bIncoming = Mode.Equals(TEXT("incoming"), ESearchCase::IgnoreCase);
	const TraceServices::ENetProfilerConnectionMode ConnMode = bIncoming ? TraceServices::Incoming : TraceServices::Outgoing;
	Out.Mode = bIncoming ? TEXT("incoming") : TEXT("outgoing");

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);

	const TraceServices::INetProfilerProvider* Provider = TraceServices::ReadNetProfilerProvider(*AnalysisSession);
	if (!Provider || Provider->GetNetTraceVersion() == 0)
	{
		Out.ErrorMessage = TEXT("no net data");
		return Out;
	}
	Out.NetTraceVersion = Provider->GetNetTraceVersion();

	// Event-type names, and the set of type indices whose name matches Filter (case-insensitive
	// substring; empty Filter matches every type). Track per-matching-type aggregates.
	TArray<FString> EventTypeNames;
	TSet<uint32> MatchTypes;
	TMap<uint32, FNetEventTypeStat> TypeStats;
	Provider->ReadEventTypes([&](const TraceServices::FNetProfilerEventType* Types, uint64 Count)
	{
		EventTypeNames.SetNum(static_cast<int32>(Count));
		for (uint64 Index = 0; Index < Count; ++Index)
		{
			const TraceServices::FNetProfilerEventType& EventType = Types[Index];
			FString Name;
			Provider->ReadName(EventType.NameIndex, [&Name](const TraceServices::FNetProfilerName& InName)
			{
				Name = InName.Name ? FString(InName.Name) : FString();
			});
			const int32 EventTypeIndex = static_cast<int32>(EventType.EventTypeIndex);
			if (EventTypeNames.IsValidIndex(EventTypeIndex))
			{
				if (Filter.IsEmpty() || Name.Contains(Filter))
				{
					MatchTypes.Add(EventType.EventTypeIndex);
				}
				EventTypeNames[EventTypeIndex] = MoveTemp(Name);
			}
		}
	});

	// Resolve the target connection (busiest in mode when negative).
	int32 TargetConnection = ConnectionIndex;
	if (TargetConnection < 0)
	{
		int32 BestConnection = INDEX_NONE;
		uint32 BestPackets = 0;
		TArray<uint32> GameInstanceIndices;
		Provider->ReadGameInstances([&GameInstanceIndices](const TraceServices::FNetProfilerGameInstance& GameInstance)
		{
			GameInstanceIndices.Add(GameInstance.GameInstanceIndex);
		});
		for (uint32 GameInstanceIndex : GameInstanceIndices)
		{
			Provider->ReadConnections(GameInstanceIndex, [&](const TraceServices::FNetProfilerConnection& Connection)
			{
				const uint32 Packets = Provider->GetPacketCount(Connection.ConnectionIndex, ConnMode);
				if (Packets > BestPackets)
				{
					BestPackets = Packets;
					BestConnection = static_cast<int32>(Connection.ConnectionIndex);
				}
			});
		}
		TargetConnection = BestConnection;
	}
	if (TargetConnection < 0)
	{
		Out.ErrorMessage = TEXT("no connection with packets in this mode");
		return Out;
	}

	const uint32 TargetConnectionU = static_cast<uint32>(TargetConnection);
	const uint32 PacketCount = Provider->GetPacketCount(TargetConnectionU, ConnMode);
	Out.ConnectionIndex = TargetConnectionU;
	Out.PacketCount = PacketCount;
	if (PacketCount == 0)
	{
		Out.bSuccess = true;
		return Out;
	}

	// Pass 1: packet timestamps (content-event enumeration doesn't carry time, so we bin by
	// the containing packet's timestamp).
	TArray<double> PacketTimes;
	PacketTimes.Reserve(PacketCount);
	double MinTime = TNumericLimits<double>::Max();
	double MaxTime = TNumericLimits<double>::Lowest();
	Provider->EnumeratePackets(TargetConnectionU, ConnMode, 0, PacketCount - 1,
		[&PacketTimes, &MinTime, &MaxTime](const TraceServices::FNetProfilerPacket& Packet)
		{
			PacketTimes.Add(Packet.TimeStamp);
			MinTime = FMath::Min(MinTime, Packet.TimeStamp);
			MaxTime = FMath::Max(MaxTime, Packet.TimeStamp);
		});
	Out.StartTime = (MinTime == TNumericLimits<double>::Max()) ? 0.0 : MinTime;
	Out.EndTime = (MaxTime == TNumericLimits<double>::Lowest()) ? 0.0 : MaxTime;

	// Pass 2: per packet, sum matching content events into the packet's time bin + per-type totals.
	TMap<int64, FNetEventTimelineBin> Bins;
	for (uint32 PacketIndex = 0; PacketIndex < PacketCount; ++PacketIndex)
	{
		const double PacketTime = PacketTimes.IsValidIndex(static_cast<int32>(PacketIndex)) ? PacketTimes[PacketIndex] : Out.StartTime;
		const int64 BinIndex = static_cast<int64>(FMath::FloorToDouble((PacketTime - Out.StartTime) / BinSeconds));

		Provider->EnumeratePacketContentEventsByPosition(TargetConnectionU, ConnMode, PacketIndex, 0, MAX_uint32,
			[&](const TraceServices::FNetProfilerContentEvent& Event)
			{
				if (!MatchTypes.Contains(Event.EventTypeIndex))
				{
					return;
				}
				const uint64 EventBits = (Event.EndPos > Event.StartPos) ? (Event.EndPos - Event.StartPos) : 0;

				Out.TotalCount++;
				Out.TotalBits += EventBits;

				FNetEventTimelineBin& Bin = Bins.FindOrAdd(BinIndex);
				Bin.StartTime = Out.StartTime + BinIndex * BinSeconds;
				Bin.Count++;
				Bin.Bits += EventBits;

				FNetEventTypeStat& TypeStat = TypeStats.FindOrAdd(Event.EventTypeIndex);
				if (TypeStat.Name.IsEmpty())
				{
					TypeStat.Name = EventTypeNames.IsValidIndex(static_cast<int32>(Event.EventTypeIndex)) ? EventTypeNames[Event.EventTypeIndex] : FString::Printf(TEXT("EventType_%u"), Event.EventTypeIndex);
				}
				TypeStat.InstanceCount++;
				TypeStat.TotalBits += EventBits;
				TypeStat.MaxBits = FMath::Max<uint32>(TypeStat.MaxBits, static_cast<uint32>(EventBits));
			});
	}

	TypeStats.GenerateValueArray(Out.Types);
	Out.Types.Sort([](const FNetEventTypeStat& A, const FNetEventTypeStat& B) { return A.TotalBits > B.TotalBits; });
	if (Out.Types.Num() > TopTypesN)
	{
		Out.Types.SetNum(TopTypesN);
	}

	Bins.GenerateValueArray(Out.Bins);
	Out.Bins.Sort([](const FNetEventTimelineBin& A, const FNetEventTimelineBin& B) { return A.StartTime < B.StartTime; });

	Out.bSuccess = true;
	return Out;
}

namespace
{
	// Resolves a [StartTime, EndTime] window for the Verse tools: negative bounds mean the session's
	// start / end, and an inverted window is swapped.
	void ResolveVerseWindow(const TraceServices::IAnalysisSession& Session, double& InOutStart, double& InOutEnd)
	{
		const double Duration = Session.GetDurationSeconds();
		if (InOutStart < 0.0)
		{
			InOutStart = 0.0;
		}
		if (InOutEnd < 0.0)
		{
			InOutEnd = Duration;
		}
		if (InOutEnd < InOutStart)
		{
			Swap(InOutStart, InOutEnd);
		}
	}

	// Must be called under the session read scope. Fills OutError and returns null when the official
	// pass produced no Verse timeline.
	const TraceServices::ITimingProfilerProvider* ReadVerseTimingProvider(const TraceServices::IAnalysisSession& Session, uint32& OutTimelineIndex, FString& OutError)
	{
		const TraceServices::ITimingProfilerProvider* Provider = TraceServices::ReadTimingProfilerProvider(Session);
		if (Provider == nullptr || !Provider->HasVerseTiming() || !Provider->GetVerseTimelineIndex(OutTimelineIndex))
		{
			OutError = TEXT("The Verse timeline is unavailable in this analysis session.");
			return nullptr;
		}
		return Provider;
	}

	bool IsVerseTimer(const TraceServices::FTimingProfilerTimer* Timer)
	{
		return Timer != nullptr && Timer->Type == TraceServices::ETimingProfilerTimerType::VerseSampling && Timer->Name != nullptr;
	}

	// FVerseAnalyzer appends one of two marker timers as the innermost event of every sampled stack:
	// ">bytecode" (whose metadata carries the source line) or ">native" (whose metadata carries the line
	// of the Verse call when the sample has one). They hold the sample's self
	// time, so the tools fold them into the enclosing function instead of listing them as functions.
	bool IsVerseBytecodeMarker(const TraceServices::FTimingProfilerTimer& Timer)
	{
		return FCString::Strcmp(Timer.Name, TEXT(">bytecode")) == 0;
	}

	bool IsVerseNativeMarker(const TraceServices::FTimingProfilerTimer& Timer)
	{
		return FCString::Strcmp(Timer.Name, TEXT(">native")) == 0;
	}

	bool IsVerseMarkerTimer(const TraceServices::FTimingProfilerTimer* Timer)
	{
		return IsVerseTimer(Timer) && (IsVerseBytecodeMarker(*Timer) || IsVerseNativeMarker(*Timer));
	}

	bool IsVerseFunctionTimer(const TraceServices::FTimingProfilerTimer* Timer)
	{
		return IsVerseTimer(Timer) && !IsVerseBytecodeMarker(*Timer) && !IsVerseNativeMarker(*Timer);
	}

	// Time a function spends in its own code, read from its direct marker children. The aggregation's
	// exclusive time is near zero for every Verse function because a marker is always the innermost event.
	struct FVerseSelfTime
	{
		double Seconds = 0.0;
		uint64 BytecodeSampleCount = 0;
		uint64 NativeSampleCount = 0;
	};

	void AddVerseMarkerSamples(FVerseSelfTime& SelfTime, const TraceServices::FTimingProfilerTimer& Marker, double Seconds, uint64 Count)
	{
		SelfTime.Seconds += Seconds;
		if (IsVerseBytecodeMarker(Marker))
		{
			SelfTime.BytecodeSampleCount += Count;
		}
		else
		{
			SelfTime.NativeSampleCount += Count;
		}
	}

	// Walks the Verse timeline over [StartTime, EndTime] once and attributes each marker leaf to the
	// function directly enclosing it, keyed by that function's timer id.
	void CollectVerseSelfTimes(const TraceServices::ITimingProfilerProvider& Provider, uint32 TimelineIndex, double StartTime, double EndTime, TMap<uint32, FVerseSelfTime>& OutSelfTimes)
	{
		const TraceServices::ITimingProfilerTimerReader& TimerReader = Provider.GetTimerReader();
		TArray<uint32> Stack; // timer index per depth of the event being enumerated
		Provider.ReadTimeline(TimelineIndex, [&Provider, &TimerReader, &Stack, &OutSelfTimes, StartTime, EndTime](const TraceServices::ITimingProfilerProvider::Timeline& Timeline)
		{
			Timeline.EnumerateEvents(StartTime, EndTime,
				[&Provider, &TimerReader, &Stack, &OutSelfTimes, StartTime, EndTime](double EventStart, double EventEnd, uint32 Depth, const TraceServices::FTimingProfilerEvent& Event)
			{
				Stack.SetNum(static_cast<int32>(Depth), EAllowShrinking::No);
				Stack.Add(Event.TimerIndex);
				if (Depth == 0)
				{
					return TraceServices::EEventEnumerate::Continue;
				}
				// Markers carrying a line are metadata timers (bit-inverted ids). Resolve them through the provider:
				// the timer reader's metadata accessors are no-op defaults.
				const TraceServices::FTimingProfilerTimer* Marker = TimerReader.GetTimer(Provider.GetOriginalTimerIdFromMetadata(Event.TimerIndex));
				if (!IsVerseMarkerTimer(Marker))
				{
					return TraceServices::EEventEnumerate::Continue;
				}
				const uint32 FunctionId = Stack[static_cast<int32>(Depth) - 1];
				if (!IsVerseFunctionTimer(TimerReader.GetTimer(FunctionId)))
				{
					return TraceServices::EEventEnumerate::Continue;
				}
				const double Seconds = FMath::Max(0.0, FMath::Min(EventEnd, EndTime) - FMath::Max(EventStart, StartTime));
				AddVerseMarkerSamples(OutSelfTimes.FindOrAdd(FunctionId), *Marker, Seconds, 1);
				return TraceServices::EEventEnumerate::Continue;
			});
		});
	}

	// Emits Root's children as call-tree entries, top TopN by inclusive time. Marker children are folded
	// into OutSelfTime when it is given and dropped otherwise (a callers tree never has any).
	void FillVerseCallTreeEntries(const TraceServices::FTimingProfilerButterflyNode& Root, int32 TopN, TArray<FVerseCallTreeEntry>& OutEntries, FVerseSelfTime* OutSelfTime)
	{
		for (const TraceServices::FTimingProfilerButterflyNode* Child : Root.Children)
		{
			if (Child == nullptr || !IsVerseTimer(Child->Timer))
			{
				continue;
			}
			if (IsVerseMarkerTimer(Child->Timer))
			{
				if (OutSelfTime != nullptr)
				{
					AddVerseMarkerSamples(*OutSelfTime, *Child->Timer, Child->InclusiveTime, Child->Count);
				}
				continue;
			}
			FVerseCallTreeEntry& Entry = OutEntries.AddDefaulted_GetRef();
			Entry.Name = Child->Timer->Name;
			Entry.Count = Child->Count;
			Entry.InclusiveMs = Child->InclusiveTime * 1000.0;
		}
		OutEntries.Sort([](const FVerseCallTreeEntry& A, const FVerseCallTreeEntry& B) { return A.InclusiveMs > B.InclusiveMs; });
		if (OutEntries.Num() > TopN)
		{
			OutEntries.SetNum(TopN);
		}
	}

	// Reads the Line field of a Verse sample marker's metadata: a CBOR map {"Offset": int, "Line": int}
	// written by FVerseAnalyzer, whose FCborWriter encodes the char keys as short byte strings. Returns
	// false when the payload has another shape.
	bool DecodeVerseSampleLine(TArrayView<const uint8> Cbor, int32& OutLine)
	{
		const uint8* Data = Cbor.GetData();
		const int32 Len = Cbor.Num();
		if (Len < 1 || (Data[0] >> 5) != 5 || (Data[0] & 0x1F) >= 24)
		{
			return false;
		}
		const int32 EntryCount = Data[0] & 0x1F;
		int32 Offset = 1;
		for (int32 Entry = 0; Entry < EntryCount; ++Entry)
		{
			if (Offset >= Len)
			{
				return false;
			}
			const uint8 KeyMajor = Data[Offset] >> 5;
			const int32 KeyLen = Data[Offset] & 0x1F;
			if ((KeyMajor != 2 && KeyMajor != 3) || KeyLen >= 24 || Offset + 1 + KeyLen > Len)
			{
				return false;
			}
			++Offset;
			const bool bIsLine = KeyLen == 4 && FMemory::Memcmp(Data + Offset, "Line", 4) == 0;
			Offset += KeyLen;
			if (bIsLine)
			{
				uint64 Value = 0;
				if (!TraceAnalysisCore::DecodeCborUint(Data, Len, Offset, Value))
				{
					return false;
				}
				OutLine = static_cast<int32>(Value);
				return true;
			}
			if (!TraceAnalysisCore::SkipCborPrimitive(Data, Len, Offset))
			{
				return false;
			}
		}
		return false;
	}
}

bool FInsightsTraceSession::IsVerseAnalysisAvailable(FString& OutError) const
{
	if (!bVerseModeEnabled || !AnalysisSession.IsValid())
	{
		OutError = UE::InsightsMCP::VerseErrors::NotEnabled;
		return false;
	}
	if (VerseSampleCount == 0)
	{
		OutError = UE::InsightsMCP::VerseErrors::NoSamples;
		return false;
	}
	return true;
}

FVerseSummaryResult FInsightsTraceSession::GetVerseSummary(double StartTime, double EndTime, int32 TopN, const FString& SortBy, const FString& Filter) const
{
	FVerseSummaryResult Out;
	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::VerseDefaults::TopResults;
	}
	if (!IsVerseAnalysisAvailable(Out.ErrorMessage))
	{
		return Out;
	}

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
	uint32 TimelineIndex = 0;
	const TraceServices::ITimingProfilerProvider* Provider = ReadVerseTimingProvider(*AnalysisSession, TimelineIndex, Out.ErrorMessage);
	if (Provider == nullptr)
	{
		return Out;
	}

	ResolveVerseWindow(*AnalysisSession, StartTime, EndTime);
	Out.StartTime = StartTime;
	Out.EndTime = EndTime;

	Provider->EnumerateVerseSamplePoints(StartTime, EndTime, [&Out](const TraceServices::FVerseSamplePoint& Sample)
	{
		++Out.SampleCount;
		if (Sample.Type == TraceServices::EVerseSampleType::Bytecode)
		{
			++Out.BytecodeSampleCount;
		}
		else
		{
			++Out.NativeSampleCount;
		}
		return TraceServices::EEnumerateResult::Continue;
	});

	TMap<uint32, FVerseSelfTime> SelfTimes;
	CollectVerseSelfTimes(*Provider, TimelineIndex, StartTime, EndTime, SelfTimes);

	// Leaving CpuThreadFilter / GpuQueueFilter unset excludes every CPU thread and GPU queue, so
	// the aggregation covers the Verse sampling timeline alone.
	TraceServices::FCreateAggregationParams Params;
	Params.IntervalStart = StartTime;
	Params.IntervalEnd = EndTime;
	Params.bIncludeVerseSampling = true;
	TUniquePtr<TraceServices::ITimingProfilerAggregation> Aggregation = Provider->CreateTimerAggregation(Params);
	if (!Aggregation.IsValid())
	{
		Out.ErrorMessage = TEXT("Verse aggregation failed.");
		return Out;
	}

	TUniquePtr<TraceServices::ITableReader<TraceServices::FTimingProfilerAggregatedStats>> Reader(Aggregation->GetTable().CreateReader());
	while (Reader.IsValid() && Reader->IsValid())
	{
		const TraceServices::FTimingProfilerAggregatedStats* Row = Reader->GetCurrentRow();
		Reader->NextRow();
		if (Row == nullptr || !IsVerseFunctionTimer(Row->Timer) || Row->InstanceCount == 0)
		{
			continue;
		}
		const FString Name(Row->Timer->Name);
		if (!Filter.IsEmpty() && !Name.Contains(Filter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		const FVerseSelfTime* SelfTime = SelfTimes.Find(Row->Timer->Id);
		FVerseFunctionStat& Stat = Out.Functions.AddDefaulted_GetRef();
		Stat.Name = Name;
		Stat.InstanceCount = Row->InstanceCount;
		Stat.TotalInclusiveMs = Row->TotalInclusiveTime * 1000.0;
		// The aggregation's exclusive time only covers gaps between samples; the function's own time
		// sits in its marker children.
		Stat.TotalExclusiveMs = (Row->TotalExclusiveTime + (SelfTime != nullptr ? SelfTime->Seconds : 0.0)) * 1000.0;
		Stat.MaxInclusiveMs = Row->MaxInclusiveTime > 0.0 ? Row->MaxInclusiveTime * 1000.0 : 0.0;
		Stat.AvgInclusiveMs = Row->AverageInclusiveTime * 1000.0;
		if (SelfTime != nullptr)
		{
			Stat.BytecodeSampleCount = SelfTime->BytecodeSampleCount;
			Stat.NativeSampleCount = SelfTime->NativeSampleCount;
		}
	}

	Out.FunctionCount = Out.Functions.Num();
	if (SortBy.Equals(TEXT("total_exclusive"), ESearchCase::IgnoreCase))
	{
		Out.Functions.Sort([](const FVerseFunctionStat& A, const FVerseFunctionStat& B) { return A.TotalExclusiveMs > B.TotalExclusiveMs; });
	}
	else if (SortBy.Equals(TEXT("max_inclusive"), ESearchCase::IgnoreCase))
	{
		Out.Functions.Sort([](const FVerseFunctionStat& A, const FVerseFunctionStat& B) { return A.MaxInclusiveMs > B.MaxInclusiveMs; });
	}
	else if (SortBy.Equals(TEXT("count"), ESearchCase::IgnoreCase))
	{
		Out.Functions.Sort([](const FVerseFunctionStat& A, const FVerseFunctionStat& B) { return A.InstanceCount > B.InstanceCount; });
	}
	else
	{
		Out.Functions.Sort([](const FVerseFunctionStat& A, const FVerseFunctionStat& B) { return A.TotalInclusiveMs > B.TotalInclusiveMs; });
	}
	if (Out.Functions.Num() > TopN)
	{
		Out.Functions.SetNum(TopN);
	}

	Out.bSuccess = true;
	return Out;
}

FVerseCallTreeResult FInsightsTraceSession::GetVerseCallTree(const FString& FunctionName, double StartTime, double EndTime, int32 TopN) const
{
	FVerseCallTreeResult Out;
	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::VerseDefaults::TopCallTreeEntries;
	}
	if (FunctionName.TrimStartAndEnd().IsEmpty())
	{
		Out.ErrorMessage = TEXT("function_name must not be empty. Use trace_verse_summary to list Verse functions.");
		return Out;
	}
	if (!IsVerseAnalysisAvailable(Out.ErrorMessage))
	{
		return Out;
	}

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
	uint32 TimelineIndex = 0;
	const TraceServices::ITimingProfilerProvider* Provider = ReadVerseTimingProvider(*AnalysisSession, TimelineIndex, Out.ErrorMessage);
	if (Provider == nullptr)
	{
		return Out;
	}

	// Exact name first, then the first case-insensitive substring match, among Verse functions only.
	const TraceServices::ITimingProfilerTimerReader& TimerReader = Provider->GetTimerReader();
	const uint32 TimerCount = TimerReader.GetTimerCount();
	int64 FoundId = -1;
	for (uint32 Id = 0; Id < TimerCount && FoundId < 0; ++Id)
	{
		const TraceServices::FTimingProfilerTimer* Timer = TimerReader.GetTimer(Id);
		if (IsVerseFunctionTimer(Timer) && FunctionName.Equals(Timer->Name, ESearchCase::CaseSensitive))
		{
			FoundId = Id;
		}
	}
	for (uint32 Id = 0; Id < TimerCount && FoundId < 0; ++Id)
	{
		const TraceServices::FTimingProfilerTimer* Timer = TimerReader.GetTimer(Id);
		if (IsVerseFunctionTimer(Timer) && FString(Timer->Name).Contains(FunctionName, ESearchCase::IgnoreCase))
		{
			FoundId = Id;
		}
	}
	if (FoundId < 0)
	{
		Out.ErrorMessage = FString::Printf(TEXT("No Verse function matches '%s'. Use trace_verse_summary to list them."), *FunctionName);
		return Out;
	}
	Out.Function = TimerReader.GetTimer(static_cast<uint32>(FoundId))->Name;

	ResolveVerseWindow(*AnalysisSession, StartTime, EndTime);
	Out.StartTime = StartTime;
	Out.EndTime = EndTime;

	TraceServices::FCreateButterflyParams Params;
	Params.IntervalStart = StartTime;
	Params.IntervalEnd = EndTime;
	Params.bIncludeVerseSampling = true;
	TUniquePtr<TraceServices::ITimingProfilerButterfly> Butterfly(Provider->CreateButterfly(Params));
	if (!Butterfly.IsValid())
	{
		Out.ErrorMessage = TEXT("Verse call-tree aggregation failed.");
		return Out;
	}

	const TraceServices::FTimingProfilerButterflyNode& CallersRoot = Butterfly->GenerateCallersTree(static_cast<uint32>(FoundId));
	Out.Count = CallersRoot.Count;
	Out.InclusiveMs = CallersRoot.InclusiveTime * 1000.0;
	FillVerseCallTreeEntries(CallersRoot, TopN, Out.Callers, nullptr);

	// The function's own time is in its marker callees; the root's exclusive time only covers gaps.
	FVerseSelfTime SelfTime;
	const TraceServices::FTimingProfilerButterflyNode& CalleesRoot = Butterfly->GenerateCalleesTree(static_cast<uint32>(FoundId));
	FillVerseCallTreeEntries(CalleesRoot, TopN, Out.Callees, &SelfTime);
	Out.ExclusiveMs = (CallersRoot.ExclusiveTime + SelfTime.Seconds) * 1000.0;
	Out.BytecodeSampleCount = SelfTime.BytecodeSampleCount;
	Out.NativeSampleCount = SelfTime.NativeSampleCount;

	Out.bSuccess = true;
	return Out;
}

FVerseTimelineResult FInsightsTraceSession::GetVerseTimeline(double StartTime, double EndTime, double BinSeconds) const
{
	FVerseTimelineResult Out;
	if (BinSeconds <= 0.0)
	{
		BinSeconds = UE::InsightsMCP::VerseDefaults::TimelineBinSeconds;
	}
	if (!IsVerseAnalysisAvailable(Out.ErrorMessage))
	{
		return Out;
	}

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
	uint32 TimelineIndex = 0;
	const TraceServices::ITimingProfilerProvider* Provider = ReadVerseTimingProvider(*AnalysisSession, TimelineIndex, Out.ErrorMessage);
	if (Provider == nullptr)
	{
		return Out;
	}

	// Explicit bounds are swapped when inverted, like the other Verse tools. Omitted bounds default
	// to the sampled span rather than the session, whose time counts from process launch.
	if (StartTime >= 0.0 && EndTime >= 0.0 && EndTime < StartTime)
	{
		Swap(StartTime, EndTime);
	}
	TArray<TraceServices::FVerseSamplePoint> Samples;
	Provider->EnumerateVerseSamplePoints(StartTime < 0.0 ? 0.0 : StartTime, EndTime < 0.0 ? TNumericLimits<double>::Max() : EndTime,
		[&Samples](const TraceServices::FVerseSamplePoint& Sample)
	{
		Samples.Add(Sample);
		return TraceServices::EEnumerateResult::Continue;
	});
	if (Samples.Num() == 0)
	{
		Out.ErrorMessage = TEXT("No Verse samples in the requested window.");
		return Out;
	}

	Out.StartTime = StartTime < 0.0 ? Samples[0].Time : StartTime;
	Out.EndTime = EndTime < 0.0 ? Samples.Last().Time : EndTime;
	const double Span = FMath::Max(Out.EndTime - Out.StartTime, 0.0);
	const int32 MaxBins = UE::InsightsMCP::VerseDefaults::MaxTimelineBins;
	if (Span / BinSeconds > MaxBins)
	{
		BinSeconds = Span / MaxBins;
	}
	Out.BinSeconds = BinSeconds;

	const int32 BinCount = FMath::Max(1, FMath::CeilToInt32(Span / BinSeconds + 1e-9));
	Out.Bins.SetNum(BinCount);
	for (int32 Index = 0; Index < BinCount; ++Index)
	{
		Out.Bins[Index].StartTime = Out.StartTime + Index * BinSeconds;
	}
	for (const TraceServices::FVerseSamplePoint& Sample : Samples)
	{
		const int32 Index = FMath::Clamp(FMath::FloorToInt32((Sample.Time - Out.StartTime) / BinSeconds), 0, BinCount - 1);
		FVerseTimelineBin& Bin = Out.Bins[Index];
		++Bin.SampleCount;
		if (Sample.Type == TraceServices::EVerseSampleType::Bytecode)
		{
			++Bin.BytecodeSampleCount;
		}
		else
		{
			++Bin.NativeSampleCount;
		}
		++Out.SampleCount;
	}

	Out.bSuccess = true;
	return Out;
}

FVerseLinesResult FInsightsTraceSession::GetVerseLines(double StartTime, double EndTime, int32 TopN, const FString& FunctionName) const
{
	FVerseLinesResult Out;
	if (TopN <= 0)
	{
		TopN = UE::InsightsMCP::VerseDefaults::TopResults;
	}
	if (!IsVerseAnalysisAvailable(Out.ErrorMessage))
	{
		return Out;
	}

	TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
	uint32 TimelineIndex = 0;
	const TraceServices::ITimingProfilerProvider* Provider = ReadVerseTimingProvider(*AnalysisSession, TimelineIndex, Out.ErrorMessage);
	if (Provider == nullptr)
	{
		return Out;
	}

	ResolveVerseWindow(*AnalysisSession, StartTime, EndTime);
	Out.StartTime = StartTime;
	Out.EndTime = EndTime;

	const TraceServices::ITimingProfilerTimerReader& TimerReader = Provider->GetTimerReader();

	struct FLineAccum
	{
		uint64 SampleCount = 0;
		double Seconds = 0.0;
	};
	TMap<TPair<uint32, int32>, FLineAccum> Accum;
	TArray<uint32> Stack; // timer index per depth of the event being enumerated

	Provider->ReadTimeline(TimelineIndex, [Provider, &TimerReader, &Stack, &Accum, &Out, &FunctionName, StartTime, EndTime](const TraceServices::ITimingProfilerProvider::Timeline& Timeline)
	{
		Timeline.EnumerateEvents(StartTime, EndTime,
			[Provider, &TimerReader, &Stack, &Accum, &Out, &FunctionName, StartTime, EndTime](double EventStart, double EventEnd, uint32 Depth, const TraceServices::FTimingProfilerEvent& Event)
		{
			Stack.SetNum(static_cast<int32>(Depth), EAllowShrinking::No);
			Stack.Add(Event.TimerIndex);
			if (Depth == 0)
			{
				return TraceServices::EEventEnumerate::Continue;
			}
			// Markers carrying a line are metadata timers (bit-inverted ids). Resolve them through the provider:
			// the timer reader's metadata accessors are no-op defaults.
			const TraceServices::FTimingProfilerTimer* Marker = TimerReader.GetTimer(Provider->GetOriginalTimerIdFromMetadata(Event.TimerIndex));
			if (!IsVerseMarkerTimer(Marker))
			{
				return TraceServices::EEventEnumerate::Continue;
			}
			int32 Line = 0;
			if (!DecodeVerseSampleLine(Provider->GetMetadata(Event.TimerIndex), Line))
			{
				return TraceServices::EEventEnumerate::Continue;
			}

			// A native marker's line is the call into the native function, so it goes to the caller: the native function timer's parent.
			const bool bIsNativeMarker = IsVerseNativeMarker(*Marker);
			const int32 FunctionDepth = static_cast<int32>(Depth) - (bIsNativeMarker ? 2 : 1);
			if (FunctionDepth < 0)
			{
				return TraceServices::EEventEnumerate::Continue;
			}
			const uint32 FunctionId = Stack[FunctionDepth];
			const TraceServices::FTimingProfilerTimer* FunctionTimer = TimerReader.GetTimer(FunctionId);
			if (!IsVerseFunctionTimer(FunctionTimer))
			{
				return TraceServices::EEventEnumerate::Continue;
			}
			if (!FunctionName.IsEmpty() && !FString(FunctionTimer->Name).Contains(FunctionName, ESearchCase::IgnoreCase))
			{
				return TraceServices::EEventEnumerate::Continue;
			}

			FLineAccum& LineStats = Accum.FindOrAdd(TPair<uint32, int32>(FunctionId, Line));
			++LineStats.SampleCount;
			LineStats.Seconds += FMath::Max(0.0, FMath::Min(EventEnd, EndTime) - FMath::Max(EventStart, StartTime));
			if (bIsNativeMarker)
			{
				++Out.NativeSampleCount;
			}
			else
			{
				++Out.BytecodeSampleCount;
			}
			return TraceServices::EEventEnumerate::Continue;
		});
	});

	for (const TPair<TPair<uint32, int32>, FLineAccum>& Pair : Accum)
	{
		const TraceServices::FTimingProfilerTimer* FunctionTimer = TimerReader.GetTimer(Pair.Key.Key);
		FVerseLineStat& Stat = Out.Lines.AddDefaulted_GetRef();
		Stat.Function = (FunctionTimer != nullptr && FunctionTimer->Name != nullptr) ? FunctionTimer->Name : TEXT("");
		Stat.Line = Pair.Key.Value;
		Stat.SampleCount = Pair.Value.SampleCount;
		Stat.TimeMs = Pair.Value.Seconds * 1000.0;
	}
	Out.LineCount = Out.Lines.Num();
	Out.Lines.Sort([](const FVerseLineStat& A, const FVerseLineStat& B) { return A.TimeMs > B.TimeMs; });
	if (Out.Lines.Num() > TopN)
	{
		Out.Lines.SetNum(TopN);
	}

	Out.bSuccess = true;
	return Out;
}
