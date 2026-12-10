// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioInsightsQuerySubsystem.h"

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "AudioDeviceManager.h"
#include "AudioInsightsEditorDashboardFactory.h"
#include "AudioInsightsEditorModule.h"
#include "AudioInsightsEditorSettings.h"
#include "AudioInsightsTraceModule.h"
#include "CoreGlobals.h"
#include "HAL/PlatformTime.h"
#include "IAudioInsightsModule.h"
#include "Insights/IUnrealInsightsModule.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Messages/BookmarkTraceMessages.h"
#include "Modules/ModuleManager.h"
#include "ProfilingDebugging/TraceAuxiliary.h"
#include "Queries/AudioInsightsQueries.h"
#include "Queries/AudioInsightsQueryUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioInsightsQuerySubsystem)

namespace UE::Audio::Insights::QuerySubsystemPrivate
{
	constexpr double StartTimeoutSeconds = 15.0;

	FTraceModule& GetTraceModule()
	{
		return static_cast<FTraceModule&>(IAudioInsightsModule::GetChecked().GetTraceModule());
	}

	// The Insights session is set when FTraceModule broadcasts OnAnalysisStarting
	bool HasAnalysisSession()
	{
		const IUnrealInsightsModule& UnrealInsightsModule = FModuleManager::LoadModuleChecked<IUnrealInsightsModule>("TraceInsights");

		return UnrealInsightsModule.GetAnalysisSession().IsValid();
	}

	void RaiseUnknownDeviceError(const int64 InDeviceId)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("No audio device has id %lld."), InDeviceId));
	}
} // namespace UE::Audio::Insights::QuerySubsystemPrivate

void UAudioInsightsQuerySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	using namespace UE::Audio::Insights::QuerySubsystemPrivate;

	Super::Initialize(Collection);

	OnAnalysisStartingHandle = GetTraceModule().OnAnalysisStarting.AddUObject(this, &UAudioInsightsQuerySubsystem::OnAnalysisStarting);
}

void UAudioInsightsQuerySubsystem::Deinitialize()
{
	using namespace UE::Audio::Insights::QuerySubsystemPrivate;

	if (IAudioInsightsModule::IsModuleLoaded())
	{
		GetTraceModule().OnAnalysisStarting.Remove(OnAnalysisStartingHandle);
	}
	
	OnAnalysisStartingHandle.Reset();

	if (PendingStart)
	{
		FTSTicker::RemoveTicker(PendingStartTickerHandle);
		PendingStartTickerHandle.Reset();

		PendingStart->SetError(TEXT("The editor shut down before trace analysis began."));
		PendingStart = nullptr;
	}

	Super::Deinitialize();
}

bool UAudioInsightsQuerySubsystem::IsAnalysisActive() const
{
	return IAudioInsightsModule::IsModuleLoaded() && IAudioInsightsModule::GetChecked().GetTraceModule().IsTraceAnalysisActive();
}

UAsyncFunctionResultVoid* UAudioInsightsQuerySubsystem::StartAnalysis()
{
	using namespace UE::Audio::Insights;
	using namespace UE::Audio::Insights::QuerySubsystemPrivate;

	check(IsInGameThread());

	if (PendingStart)
	{
		return PendingStart;
	}

	if (const TSharedPtr<FEditorDashboardFactory> DashboardFactory = FAudioInsightsEditorModule::GetChecked().GetDashboardFactory(); DashboardFactory.IsValid())
	{
		DashboardFactory->InitDefaultDevice();
	}

	UAsyncFunctionResultVoid* const Result = NewObject<UAsyncFunctionResultVoid>();

	// The session can begin before StartTraceAnalysis returns
	const uint32 Generation = AnalysisGeneration.load();

	FTraceModule& TraceModule = GetTraceModule();
	if (TraceModule.IsTraceAnalysisActive())
	{
		// Analysis is active before its session begins, e.g. while the direct trace connection is still pending
		if (HasAnalysisSession())
		{
			Result->SetCompleted();

			return Result;
		}
	}
	else
	{
		// A trace that is already connected was started elsewhere (e.g. the Insights record button); latch onto it instead of monitoring directly
		const ETraceMode TraceMode = FTraceAuxiliary::IsConnected() ? ETraceMode::Recording : ETraceMode::Monitoring;
		
		TraceModule.StartTraceAnalysis(GetDefault<UAudioInsightsEditorSettings>()->bOnlyTraceAudioChannels, TraceMode);

		if (!TraceModule.IsTraceAnalysisActive())
		{
			Result->SetError(TEXT("Trace failed to start. The Unreal Trace Server may not be running."));

			return Result;
		}

		if (AnalysisGeneration.load() != Generation)
		{
			Result->SetCompleted();

			return Result;
		}
	}

	PendingStart = Result;
	PendingStartGeneration = Generation;
	PendingStartRequestTime = FPlatformTime::Seconds();
	PendingStartTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAudioInsightsQuerySubsystem::TickPendingStart));

	return Result;
}

void UAudioInsightsQuerySubsystem::StopAnalysis()
{
	if (!RequireAnalysisActive())
	{
		return;
	}

	IAudioInsightsTraceModule& TraceModule = IAudioInsightsModule::GetChecked().GetTraceModule();
	
	if (!TraceModule.IsAudioInsightsTrace())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The trace was started outside Audio Insights; stop it from where it was started."));

		return;
	}

	TraceModule.StopTraceAnalysis();
}

TArray<FAudioInsightsAudioDevice> UAudioInsightsQuerySubsystem::GetAudioDevices() const
{
	using namespace UE::Audio::Insights;

	TArray<FAudioInsightsAudioDevice> Devices;

	const FAudioDeviceManager* const DeviceManager = FAudioDeviceManager::Get();
	
	if (DeviceManager == nullptr)
	{
		return Devices;
	}

	const ::Audio::FDeviceId SelectedDeviceId = FAudioInsightsEditorModule::GetChecked().GetDeviceId();
	
	DeviceManager->IterateOverAllDevices([&Devices, SelectedDeviceId](::Audio::FDeviceId InDeviceId, const FAudioDevice*)
	{
		Devices.Add(FAudioInsightsAudioDevice{
			.DeviceId    = static_cast<int64>(InDeviceId),
			.DisplayName = FEditorDashboardFactory::GetDeviceDisplayName(InDeviceId).ToString(),
			.bIsSelected = InDeviceId == SelectedDeviceId });
	});

	return Devices;
}

FAudioInsightsTimeInfo UAudioInsightsQuerySubsystem::GetTimeInfo() const
{
	if (!RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::GetTimeInfo();
}

double UAudioInsightsQuerySubsystem::AddBookmark(const FString& Label)
{
	if (!RequireAnalysisActive())
	{
		return 0.0;
	}

	UE::Audio::Insights::TraceAudioInsightsBookmark(Label);

	// Trace timestamps count from engine start, the same approximation the dashboards use for the current trace time
	return FPlatformTime::Seconds() - GStartTime;
}

TArray<FAudioInsightsBookmark> UAudioInsightsQuerySubsystem::FindBookmarks(double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindBookmarks(StartTime, EndTime);
}

TArray<FAudioInsightsSound> UAudioInsightsQuerySubsystem::FindSounds(const FAudioInsightsSoundFilter& Filter) const
{
	if (!RequireKnownDevice(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindSounds(Filter);
}

TArray<FAudioInsightsHistorySeries> UAudioInsightsQuerySubsystem::GetSoundHistory(const FAudioInsightsSoundFilter& Filter, const TArray<EAudioInsightsSoundParameter>& Parameters, double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireDeviceIdInRange(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::GetSoundHistory(Filter, Parameters, StartTime, EndTime);
}

TArray<FAudioInsightsVirtualLoop> UAudioInsightsQuerySubsystem::FindVirtualLoops(const FAudioInsightsVirtualLoopFilter& Filter) const
{
	if (!RequireKnownDevice(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindVirtualLoops(Filter);
}

TArray<FAudioInsightsHistorySeries> UAudioInsightsQuerySubsystem::GetVirtualLoopHistory(const FAudioInsightsVirtualLoopFilter& Filter, const TArray<EAudioInsightsVirtualLoopParameter>& Parameters, double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireDeviceIdInRange(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::GetVirtualLoopHistory(Filter, Parameters, StartTime, EndTime);
}

TArray<FAudioInsightsSubmix> UAudioInsightsQuerySubsystem::FindSubmixes(const FAudioInsightsSubmixFilter& Filter) const
{
	if (!RequireKnownDevice(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindSubmixes(Filter);
}

TArray<FAudioInsightsHistorySeries> UAudioInsightsQuerySubsystem::GetSubmixHistory(const FAudioInsightsSubmixFilter& Filter, const TArray<EAudioInsightsSubmixParameter>& Parameters, double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireDeviceIdInRange(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::GetSubmixHistory(Filter, Parameters, StartTime, EndTime);
}

TArray<FAudioInsightsAudioBus> UAudioInsightsQuerySubsystem::FindAudioBuses(const FAudioInsightsAudioBusFilter& Filter) const
{
	if (!RequireKnownDevice(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindAudioBuses(Filter);
}

TArray<FAudioInsightsHistorySeries> UAudioInsightsQuerySubsystem::GetAudioBusHistory(const FAudioInsightsAudioBusFilter& Filter, const TArray<EAudioInsightsAudioBusParameter>& Parameters, double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireDeviceIdInRange(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::GetAudioBusHistory(Filter, Parameters, StartTime, EndTime);
}

TArray<FAudioInsightsOutputLoudness> UAudioInsightsQuerySubsystem::FindOutputLoudness(const FAudioInsightsOutputLoudnessFilter& Filter) const
{
	if (!RequireKnownDevice(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindOutputLoudness(Filter);
}

TArray<FAudioInsightsHistorySeries> UAudioInsightsQuerySubsystem::GetOutputLoudnessHistory(const FAudioInsightsOutputLoudnessFilter& Filter, const TArray<EAudioInsightsOutputLoudnessParameter>& Parameters, double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireDeviceIdInRange(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::GetOutputLoudnessHistory(Filter, Parameters, StartTime, EndTime);
}

TArray<FAudioInsightsAudioEvent> UAudioInsightsQuerySubsystem::FindAudioEvents(const FAudioInsightsAudioEventFilter& Filter, double StartTime, double EndTime) const
{
	if (!RequireTimeRange(StartTime, EndTime) || !RequireDeviceIdInRange(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindAudioEvents(Filter, StartTime, EndTime);
}

FAudioInsightsSignalFlowGraph UAudioInsightsQuerySubsystem::FindSignalFlow(const FAudioInsightsSignalFlowFilter& Filter) const
{
	if (!RequireKnownDevice(Filter.DeviceId) || !RequireAnalysisActive())
	{
		return {};
	}

	return UE::Audio::Insights::Queries::FindSignalFlow(Filter);
}

bool UAudioInsightsQuerySubsystem::RequireAnalysisActive() const
{
	if (!IsAnalysisActive())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Audio Insights trace analysis is not running. Call StartAnalysis first."));

		return false;
	}

	return true;
}

bool UAudioInsightsQuerySubsystem::RequireKnownDevice(const int64 InDeviceId) const
{
	using namespace UE::Audio::Insights::QuerySubsystemPrivate;

	if (!UE::Audio::Insights::Queries::IsKnownAudioDevice(InDeviceId))
	{
		RaiseUnknownDeviceError(InDeviceId);

		return false;
	}

	return true;
}

bool UAudioInsightsQuerySubsystem::RequireDeviceIdInRange(const int64 InDeviceId) const
{
	using namespace UE::Audio::Insights::QuerySubsystemPrivate;

	if (!UE::Audio::Insights::Queries::IsAudioDeviceIdInRange(InDeviceId))
	{
		RaiseUnknownDeviceError(InDeviceId);

		return false;
	}

	return true;
}

bool UAudioInsightsQuerySubsystem::RequireTimeRange(const double InStartTime, const double InEndTime) const
{
	if (InStartTime > InEndTime)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("StartTime (%g) must not be later than EndTime (%g)."), InStartTime, InEndTime));

		return false;
	}

	return true;
}

void UAudioInsightsQuerySubsystem::OnAnalysisStarting(const double InTimestamp)
{
	++AnalysisGeneration;
}

bool UAudioInsightsQuerySubsystem::TickPendingStart(float InDeltaTime)
{
	using namespace UE::Audio::Insights::QuerySubsystemPrivate;

	check(PendingStart);

	FString Error;
	
	if (AnalysisGeneration.load() == PendingStartGeneration)
	{
		if (!IsAnalysisActive())
		{
			Error = TEXT("Trace analysis stopped before it began.");
		}
		else if (PendingStart->IsCanceled())
		{
			Error = TEXT("Canceled.");
		}
		else if (FPlatformTime::Seconds() - PendingStartRequestTime > StartTimeoutSeconds)
		{
			Error = FString::Printf(TEXT("Trace analysis did not begin within %.0f seconds."), StartTimeoutSeconds);
		}
		else
		{
			return true;
		}
	}

	UAsyncFunctionResultVoid* const Result = PendingStart;
	
	PendingStart = nullptr;
	PendingStartTickerHandle.Reset();

	if (Error.IsEmpty())
	{
		Result->SetCompleted();
	}
	else
	{
		Result->SetError(Error);
	}

	return false;
}
