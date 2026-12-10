// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxTimecodeProvider.h"

#include "IRivermaxCoreModule.h"
#include "IRivermaxManager.h"
#include "RivermaxMediaLog.h"
#include "RivermaxPTPUtils.h"

#define LOCTEXT_NAMESPACE "RivermaxTimecodeProvider"

namespace UE::RivermaxMedia::Private
{
	/** Returns the Rivermax manager, or null if RivermaxCore module isn't loaded. */
	static TSharedPtr<UE::RivermaxCore::IRivermaxManager> GetRivermaxManager()
	{
		IRivermaxCoreModule* RivermaxModule = FModuleManager::GetModulePtr<IRivermaxCoreModule>("RivermaxCore");
		return RivermaxModule ? RivermaxModule->GetRivermaxManager() : nullptr;
	}
}


bool URivermaxTimecodeProvider::FetchTimecode(FQualifiedFrameTime& OutFrameTime)
{
	IRivermaxCoreModule* RivermaxModule = FModuleManager::GetModulePtr<IRivermaxCoreModule>("RivermaxCore");
	if (RivermaxModule && RivermaxModule->GetRivermaxManager() && RivermaxModule->GetRivermaxManager()->IsLibraryInitialized())
	{
		// Get rivermax clock time, and truncate to timespan tick's resolution (100ns / tick)
		const uint64 CurrentTime = RivermaxModule->GetRivermaxManager()->GetTime();
		FTimespan CurrentTimespan = FTimespan(CurrentTime / ETimespan::NanosecondsPerTick);

		// Adjust for daylight saving that might be required
		CurrentTimespan -= FTimespan(DaylightSavingTimeHourOffset, 0, 0);

		// Convert from TAI PTP Time to UTC
		CurrentTimespan -= FTimespan(0, 0, UTCSecondsOffset);

		constexpr bool bRollOver = true;
		FTimecode Timecode = FTimecode::FromTimespan(CurrentTimespan, FrameRate, bRollOver);
		OutFrameTime = FQualifiedFrameTime(Timecode, FrameRate);

		// Adjust timecode to match LTC Timecode that should be one frame late because of LTC transport. 
		OutFrameTime.Time.FrameNumber -= FFrameNumber(PTPToLTCTimecodeFrameOffset);

		return true;
	}

	return false;
}

bool URivermaxTimecodeProvider::Initialize(class UEngine* InEngine)
{
	State = ETimecodeProviderSynchronizationState::Closed;

	TSharedPtr<UE::RivermaxCore::IRivermaxManager> Manager = UE::RivermaxMedia::Private::GetRivermaxManager();
	if (!Manager)
	{
		UE_LOGF(LogRivermaxMedia, Warning, "Can't initialize Rivermax TimecodeProvider, Rivermax Core Module isn't available.");
		State = ETimecodeProviderSynchronizationState::Error;
		return false;
	}

	// On engine startup, the timecode provider is initialized before Rivermax library is loaded. Wait for it.
	if (!Manager->IsManagerInitialized())
	{
		UE_LOGF(LogRivermaxMedia, Log, "Rivermax TimecodeProvider is waiting for Rivermax library initialization.");
		State = ETimecodeProviderSynchronizationState::Synchronizing;
		Manager->OnPostRivermaxManagerInit().RemoveAll(this);
		Manager->OnPostRivermaxManagerInit().AddUObject(this, &URivermaxTimecodeProvider::OnRivermaxManagerInitialized);
		return true;
	}

	return InitializeFromManager(*Manager);
}

void URivermaxTimecodeProvider::Shutdown(class UEngine* InEngine)
{
	State = ETimecodeProviderSynchronizationState::Closed;

	if (TSharedPtr<UE::RivermaxCore::IRivermaxManager> Manager = UE::RivermaxMedia::Private::GetRivermaxManager())
	{
		Manager->OnPostRivermaxManagerInit().RemoveAll(this);
	}
}

void URivermaxTimecodeProvider::OnRivermaxManagerInitialized()
{
	// Shutdown may have been called while waiting
	if (State != ETimecodeProviderSynchronizationState::Synchronizing)
	{
		return;
	}

	if (TSharedPtr<UE::RivermaxCore::IRivermaxManager> Manager = UE::RivermaxMedia::Private::GetRivermaxManager())
	{
		InitializeFromManager(*Manager);
	}
	else
	{
		UE_LOGF(LogRivermaxMedia, Warning, "Can't initialize Rivermax TimecodeProvider, Rivermax Core Module isn't available.");
		State = ETimecodeProviderSynchronizationState::Error;
	}
}

bool URivermaxTimecodeProvider::InitializeFromManager(UE::RivermaxCore::IRivermaxManager& Manager)
{
	if (!Manager.ValidateLibraryIsLoaded())
	{
		UE_LOGF(LogRivermaxMedia, Warning, "Can't initialize Rivermax TimecodeProvider, library isn't initialized.");
		State = ETimecodeProviderSynchronizationState::Error;
		return false;
	}

	if (Manager.GetDevices().Num() <= 0)
	{
		UE_LOGF(LogRivermaxMedia, Warning, "Can't initialize Rivermax TimecodeProvider, no compatible devices were found.");
		State = ETimecodeProviderSynchronizationState::Error;
		return false;
	}

	const ERivermaxTimeSource TimeSource = Manager.GetTimeSource();
	if ((TimeSource != ERivermaxTimeSource::PTP) && (TimeSource != ERivermaxTimeSource::System))
	{
		UE_LOGF(LogRivermaxMedia, Warning, "Can't initialize Rivermax TimecodeProvider, Rivermax clock type isn't supported.");
		State = ETimecodeProviderSynchronizationState::Error;
		return false;
	}

	if (TimeSource == ERivermaxTimeSource::System)
	{
		UE_LOGF(LogRivermaxMedia, Warning, "Rivermax clock is using system time. Make sure it's synchronized to PTP to get expected results.");
	}

	State = ETimecodeProviderSynchronizationState::Synchronized;

	return true;
}

#undef LOCTEXT_NAMESPACE
