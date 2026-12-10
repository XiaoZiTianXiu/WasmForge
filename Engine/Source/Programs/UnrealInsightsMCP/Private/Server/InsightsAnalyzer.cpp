// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InsightsAnalyzer.h"
#include "StatsDecoders.h"
#include "TraceSession.h"

#include "TraceServices/Utils.h"

FInsightsAnalyzer::FInsightsAnalyzer(
	FSessionMetadata& InMetadata,
	FFrameData& InFrameData,
	TMap<uint16, FCounterInfo>& InCounterInfoMap,
	TMap<uint16, TArray<FCounterSample>>& InCounterSamples)
	: Metadata(InMetadata)
	, FrameData(InFrameData)
	, CounterInfoMapRef(InCounterInfoMap)
	, CounterSamplesRef(InCounterSamples)
{
}

void FInsightsAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	FInterfaceBuilder& Builder = Context.InterfaceBuilder;
	Builder.RouteEvent(RouteId_DiagSession2, "Diagnostics", "Session2");
	Builder.RouteEvent(RouteId_BeginFrame, "Misc", "BeginFrame");
	Builder.RouteEvent(RouteId_StatsSpec, "Stats", "Spec");
	Builder.RouteEvent(RouteId_StatsEventBatch, "Stats", "EventBatch");
	Builder.RouteEvent(RouteId_StatsEventBatch2, "Stats", "EventBatch2");
}

bool FInsightsAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	switch (RouteId)
	{
	case RouteId_DiagSession2:
		OnDiagnosticsSession2(Context);
		break;
	case RouteId_BeginFrame:
		OnBeginFrame(Context);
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
	default:
		break;
	}
	return true;
}

void FInsightsAnalyzer::OnDiagnosticsSession2(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;

	EventData.GetString("Platform", Metadata.Platform);
	EventData.GetString("AppName", Metadata.AppName);
	EventData.GetString("ProjectName", Metadata.ProjectName);
	EventData.GetString("Branch", Metadata.Branch);
	EventData.GetString("BuildVersion", Metadata.BuildVersion);
	EventData.GetString("CommandLine", Metadata.CommandLine);
	Metadata.Changelist = EventData.GetValue<uint32>("Changelist", 0);
	Metadata.ConfigurationType = EventData.GetValue<uint8>("ConfigurationType", 0);
	Metadata.TargetType = EventData.GetValue<uint8>("TargetType", 0);
	Metadata.bIsValid = true;
}

void FInsightsAnalyzer::OnBeginFrame(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;
	uint8 FrameType = EventData.GetValue<uint8>("FrameType", 0);
	uint64 Cycle = EventData.GetValue<uint64>("Cycle", 0);
	double Time = Context.EventTime.AsSeconds(Cycle);

	FrameData.FrameStartTimes.FindOrAdd(FrameType).Add(Time);
}

void FInsightsAnalyzer::OnStatsSpec(const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;
	uint32 StatId = EventData.GetValue<uint32>("Id", 0);

	FStatSpec& Spec = StatSpecs.FindOrAdd(StatId);

	if (!EventData.GetString("Name", Spec.Name))
	{
		const uint8* Attachment = EventData.GetAttachment();
		if (Attachment)
		{
			Spec.Name = FString(reinterpret_cast<const ANSICHAR*>(Attachment));
		}
	}
	EventData.GetString("Group", Spec.Group);
	Spec.bIsFloat = EventData.GetValue<bool>("IsFloatingPoint", false);

	// Assign a counter ID and register in session (may already exist from early batch)
	if (Spec.MappedCounterId == 0)
	{
		Spec.MappedCounterId = NextStatsCounterId++;
		CounterInfoMapRef.Add(Spec.MappedCounterId, FCounterInfo());
	}

	FCounterInfo& Info = CounterInfoMapRef.FindChecked(Spec.MappedCounterId);
	Info.Name = Spec.Name;
	Info.Group = Spec.Group;
	Info.bIsFloat = Spec.bIsFloat;
	Info.CounterId = Spec.MappedCounterId;
}

void FInsightsAnalyzer::OnStatsEventBatch(const FOnEventContext& Context, bool bV2)
{
	uint32 ThreadId = TraceAnalysisCore::GetThreadIdField(Context);
	FThreadState& ThreadState = GetThreadState(ThreadId);

	// The shared walk owns the byte decode; MCP's disposition is to promote every op to a double
	// counter sample (integer ops included) and to auto-create a "Stat_%u" spec for any id not yet
	// seen via a Stats::Spec event. Promotion and unknown-name formatting are frontend policy, not
	// the decoder's.
	TraceAnalysisCore::WalkStatsEventBatch(Context, bV2, ThreadState.LastCycle,
		[this](const TraceAnalysisCore::FDecodedStatOp& Op)
		{
			const double Value = Op.bIsFloat ? Op.DoubleValue : static_cast<double>(Op.IntValue);

			FStatSpec& Spec = StatSpecs.FindOrAdd(Op.StatId);
			if (Spec.MappedCounterId == 0)
			{
				Spec.MappedCounterId = NextStatsCounterId++;
				Spec.Name = FString::Printf(TEXT("Stat_%u"), Op.StatId);

				FCounterInfo Info;
				Info.Name = Spec.Name;
				Info.CounterId = Spec.MappedCounterId;
				CounterInfoMapRef.Add(Spec.MappedCounterId, MoveTemp(Info));
			}

			FCounterSample Sample;
			Sample.Time = Op.Time;
			Sample.Value = Value;
			CounterSamplesRef.FindOrAdd(Spec.MappedCounterId).Add(Sample);
		});
}

FInsightsAnalyzer::FThreadState& FInsightsAnalyzer::GetThreadState(uint32 ThreadId)
{
	TSharedPtr<FThreadState>& Slot = ThreadStates.FindOrAdd(ThreadId);
	if (!Slot.IsValid())
	{
		Slot = MakeShared<FThreadState>();
	}
	return *Slot;
}
