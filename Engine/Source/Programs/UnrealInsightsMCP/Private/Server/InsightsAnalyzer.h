// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Trace/Analyzer.h"

struct FSessionMetadata;
struct FFrameData;
struct FCounterInfo;
struct FCounterSample;

/**
 * Custom IAnalyzer for session metadata (Diagnostics::Session2), frame events
 * (BeginFrame), and Stats-channel counters (StatsSpec, StatsEventBatch,
 * StatsEventBatch2).
 *
 * Stats-channel counter ids are offset by +10000 to avoid collision with the
 * Counters-channel ids produced by the Counters factory analyzer.
 */
class FInsightsAnalyzer : public UE::Trace::IAnalyzer
{
public:
	/**
	 * @param InMetadata       Session-owned metadata struct populated from Diagnostics::Session2.
	 * @param InFrameData      Session-owned frame data populated from BeginFrame events.
	 * @param InCounterInfoMap Session-owned counter info map; Stats-channel counters are added here.
	 * @param InCounterSamples Session-owned counter samples map; Stats-channel samples are written here.
	 */
	FInsightsAnalyzer(FSessionMetadata& InMetadata, FFrameData& InFrameData,
		TMap<uint16, FCounterInfo>& InCounterInfoMap,
		TMap<uint16, TArray<FCounterSample>>& InCounterSamples);

	// UE::Trace::IAnalyzer -- base interface documents semantics.
	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	static constexpr uint16 RouteId_DiagSession2 = 0;
	static constexpr uint16 RouteId_BeginFrame = 1;
	static constexpr uint16 RouteId_StatsSpec = 2;
	static constexpr uint16 RouteId_StatsEventBatch = 3;
	static constexpr uint16 RouteId_StatsEventBatch2 = 4;

	void OnDiagnosticsSession2(const FOnEventContext& Context);
	void OnBeginFrame(const FOnEventContext& Context);
	void OnStatsSpec(const FOnEventContext& Context);
	void OnStatsEventBatch(const FOnEventContext& Context, bool bV2);

	FSessionMetadata& Metadata;
	FFrameData& FrameData;
	TMap<uint16, FCounterInfo>& CounterInfoMapRef;
	TMap<uint16, TArray<FCounterSample>>& CounterSamplesRef;

	struct FStatSpec
	{
		FString Name;
		FString Group;
		bool bIsFloat = false;
		uint16 MappedCounterId = 0; // our counter ID
	};

	struct FThreadState
	{
		uint64 LastCycle = 0;
	};

	TMap<uint32, FStatSpec> StatSpecs;          // keyed by StatId
	TMap<uint32, TSharedPtr<FThreadState>> ThreadStates;
	uint16 NextStatsCounterId = 10000; // offset to avoid collision with Counters-channel IDs

	FThreadState& GetThreadState(uint32 ThreadId);
};
