// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include <atomic>

#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "EditorSubsystem.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "UObject/ObjectPtr.h"

#include "AudioInsightsQuerySubsystem.generated.h"

#define UE_API AUDIOINSIGHTSEDITOR_API

class UAsyncFunctionResultVoid;

// Script entry point for Audio Insights queries. Plugins attach their own queries as ScriptMethod functions that take this subsystem first.
// Queries read the running trace analysis on the game thread. Methods raise script errors for caller mistakes (reversed time range,
// unknown device) and while analysis is not running, never for an empty result.
UCLASS(MinimalAPI)
class UAudioInsightsQuerySubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	// UEditorSubsystem interface overrides
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API bool IsAnalysisActive() const;

	// Starts trace analysis the way the Audio Insights tab does, selecting the tab's default device if none is selected.
	// Completes once the analysis session has begun, immediately if it already has.
	// The subsystem keeps the result alive until it completes, so callers don't need to hold a reference to it.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API UAsyncFunctionResultVoid* StartAnalysis();

	// Stops trace analysis started by Audio Insights. Raises for a trace started elsewhere, which keeps running.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API void StopAnalysis();

	// Every audio device; bIsSelected marks the one the UI world filter shows.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsAudioDevice> GetAudioDevices() const;

	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API FAudioInsightsTimeInfo GetTimeInfo() const;

	// Emits an Audio Insights bookmark and returns its approximate trace time. FindBookmarks returns the exact time once the bookmark is analyzed.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API double AddBookmark(const FString& Label);

	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsBookmark> FindBookmarks(double StartTime, double EndTime) const;

	// Latest values of the playing sounds the filter matches. An empty filter returns every playing sound.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsSound> FindSounds(const FAudioInsightsSoundFilter& Filter) const;

	// One series per matched sound and parameter between StartTime and EndTime, read from the cache. Covers sounds that stopped within the window.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsHistorySeries> GetSoundHistory(const FAudioInsightsSoundFilter& Filter, const TArray<EAudioInsightsSoundParameter>& Parameters, double StartTime, double EndTime) const;

	// Latest values of the virtualized looping sounds the filter matches. An empty filter returns every virtualized loop.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsVirtualLoop> FindVirtualLoops(const FAudioInsightsVirtualLoopFilter& Filter) const;

	// One series per matched virtualized loop and parameter between StartTime and EndTime, read from the cache. Covers loops realized or stopped within the window.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsHistorySeries> GetVirtualLoopHistory(const FAudioInsightsVirtualLoopFilter& Filter, const TArray<EAudioInsightsVirtualLoopParameter>& Parameters, double StartTime, double EndTime) const;

	// Latest values of the submixes the filter matches. In the editor an empty filter returns every submix asset, loaded or not.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsSubmix> FindSubmixes(const FAudioInsightsSubmixFilter& Filter) const;

	// One series per matched submix and parameter between StartTime and EndTime, read from the cache. Envelope has one series per channel.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsHistorySeries> GetSubmixHistory(const FAudioInsightsSubmixFilter& Filter, const TArray<EAudioInsightsSubmixParameter>& Parameters, double StartTime, double EndTime) const;

	// Latest values of the audio buses the filter matches. In the editor an empty filter returns every audio bus asset, active or not.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsAudioBus> FindAudioBuses(const FAudioInsightsAudioBusFilter& Filter) const;

	// One series per matched audio bus and parameter between StartTime and EndTime, read from the cache. Envelope has one series per channel.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsHistorySeries> GetAudioBusHistory(const FAudioInsightsAudioBusFilter& Filter, const TArray<EAudioInsightsAudioBusParameter>& Parameters, double StartTime, double EndTime) const;

	// Latest output loudness of the filter's device, one entry per measured main submix (normally one).
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsOutputLoudness> FindOutputLoudness(const FAudioInsightsOutputLoudnessFilter& Filter) const;

	// One series per measured main submix and parameter between StartTime and EndTime, read from the cache.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsHistorySeries> GetOutputLoudnessHistory(const FAudioInsightsOutputLoudnessFilter& Filter, const TArray<EAudioInsightsOutputLoudnessParameter>& Parameters, double StartTime, double EndTime) const;

	// Event Log events the filter matches between StartTime and EndTime, read from the cache, oldest first.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API TArray<FAudioInsightsAudioEvent> FindAudioEvents(const FAudioInsightsAudioEventFilter& Filter, double StartTime, double EndTime) const;

	// Signal flow nodes the filter matches plus the nodes directly connected to them, with the connections that touch a matched node.
	// An empty filter returns the whole graph of the device.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries")
	UE_API FAudioInsightsSignalFlowGraph FindSignalFlow(const FAudioInsightsSignalFlowFilter& Filter) const;

	// Checks shared by every hub method and by plugin ScriptMethod libraries. Each raises a script error and returns false when it fails.
	UE_API bool RequireAnalysisActive() const;
	
	UE_API bool RequireKnownDevice(const int64 InDeviceId) const;
	
	// For history queries, which also accept ids of destroyed devices, e.g. a PIE device after PIE ends; the cache keeps their data.
	UE_API bool RequireDeviceIdInRange(const int64 InDeviceId) const;
	
	UE_API bool RequireTimeRange(const double InStartTime, const double InEndTime) const;

private:
	void OnAnalysisStarting(const double InTimestamp);
	bool TickPendingStart(float InDeltaTime);

	UPROPERTY(Transient)
	TObjectPtr<UAsyncFunctionResultVoid> PendingStart;

	FTSTicker::FDelegateHandle PendingStartTickerHandle;
	FDelegateHandle OnAnalysisStartingHandle;

	double PendingStartRequestTime = 0.0;
	uint32 PendingStartGeneration  = 0;

	// Bumped each time an analysis session begins; the trace module broadcasts it from the analysis thread.
	std::atomic<uint32> AnalysisGeneration { 0 };
};

#undef UE_API
