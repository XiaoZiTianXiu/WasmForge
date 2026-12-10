// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentPluginToolset.h"

#include "AgentPluginToolsetAsync.h"
#include "AgentCapability.h"

#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Containers/Array.h"
#include "HAL/CriticalSection.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Templates/Function.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::AgentPluginToolset::Private
{
	thread_local const FString* CurrentWorkingDirectory = nullptr;
	thread_local const TArray<FString>* CurrentAgentPluginDirectories = nullptr;
}

namespace UE::AgentPluginToolset
{
	FScopedExecutionSettings::FScopedExecutionSettings(const FString& WorkingDirectory, const TArray<FString>* AgentPluginDirectories) : ScopedWorkingDirectory(WorkingDirectory), PreviousWorkingDirectory(UE::AgentPluginToolset::Private::CurrentWorkingDirectory), PreviousAgentPluginDirectories(UE::AgentPluginToolset::Private::CurrentAgentPluginDirectories)
	{
		if (AgentPluginDirectories)
		{
			ScopedAgentPluginDirectories = *AgentPluginDirectories;
		}
		UE::AgentPluginToolset::Private::CurrentWorkingDirectory = &ScopedWorkingDirectory;
		UE::AgentPluginToolset::Private::CurrentAgentPluginDirectories = ScopedAgentPluginDirectories.IsSet() ? &ScopedAgentPluginDirectories.GetValue() : nullptr;
	}

	FScopedExecutionSettings::~FScopedExecutionSettings()
	{
		UE::AgentPluginToolset::Private::CurrentWorkingDirectory = PreviousWorkingDirectory;
		UE::AgentPluginToolset::Private::CurrentAgentPluginDirectories = PreviousAgentPluginDirectories;
	}
}

namespace UE::AgentPluginToolset::Private
{
	using EDiscoveryCapabilityType = UE::AgentCapability::ECapabilityType;
	using EDiscoveryManifestStatus = UE::AgentCapability::EManifestStatus;

	// The adapter casts shared enum values into its public types.
	static_assert(static_cast<uint8>(EDiscoveryCapabilityType::Plugin) == static_cast<uint8>(EAgentPluginCapabilityType::Plugin));
	static_assert(static_cast<uint8>(EDiscoveryCapabilityType::Skill) == static_cast<uint8>(EAgentPluginCapabilityType::Skill));
	static_assert(static_cast<uint8>(EDiscoveryCapabilityType::Agent) == static_cast<uint8>(EAgentPluginCapabilityType::Agent));
	static_assert(static_cast<uint8>(EDiscoveryCapabilityType::WorkspaceInstructions) ==
		static_cast<uint8>(EAgentPluginCapabilityType::WorkspaceInstructions));
	static_assert(static_cast<uint8>(EDiscoveryManifestStatus::Invalid) == static_cast<uint8>(EAgentPluginManifestStatus::Invalid));
	static_assert(static_cast<uint8>(EDiscoveryManifestStatus::Unselected) == static_cast<uint8>(EAgentPluginManifestStatus::Unselected));
	static_assert(static_cast<uint8>(EDiscoveryManifestStatus::Selected) == static_cast<uint8>(EAgentPluginManifestStatus::Selected));

	FCriticalSection& GetAgentPluginDirectoriesLock()
	{
		static FCriticalSection Lock;
		return Lock;
	}

	TArray<FString>& GetApplicationAgentPluginDirectoriesStorage()
	{
		static TArray<FString> Storage;
		return Storage;
	}

	TArray<FString> ResolveAgentPluginDirectories()
	{
		TArray<FString> AgentPluginDirectories;
		if (CurrentAgentPluginDirectories)
		{
			AgentPluginDirectories = *CurrentAgentPluginDirectories;
		}
		else
		{
			FScopeLock Lock(&GetAgentPluginDirectoriesLock());
			AgentPluginDirectories = GetApplicationAgentPluginDirectoriesStorage();
		}
		return UE::AgentCapability::NormalizeAgentPluginDirectories(AgentPluginDirectories);
	}

	UE::AgentCapability::FDiscoverySettings CaptureDiscoverySettings()
	{
		UE::AgentCapability::FDiscoverySettings Settings;
		Settings.AgentPluginDirectories = ResolveAgentPluginDirectories();
		Settings.WorkingDirectory = CurrentWorkingDirectory && !CurrentWorkingDirectory->IsEmpty() ? *CurrentWorkingDirectory : FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		Settings.WorkingDirectory = UE::AgentCapability::NormalizeDirectory(Settings.WorkingDirectory);
		return Settings;
	}

	FAgentPluginCapabilityListResult BuildCapabilityListing(const UE::AgentCapability::FDiscoverySettings& Settings, TFunction<bool()>&& IsCanceled)
	{
		UE::AgentCapability::FCapabilityListResult Discovered = UE::AgentCapability::BuildCapabilityListing(Settings, MoveTemp(IsCanceled));
		FAgentPluginCapabilityListResult Listing;
		Listing.Warnings = MoveTemp(Discovered.Warnings);
		for (const UE::AgentCapability::FCapability& Source : Discovered.Capabilities)
		{
			FAgentPluginCapability& Capability = Listing.Capabilities.AddDefaulted_GetRef();
			Capability.Id = Source.Id;
			Capability.Type = static_cast<EAgentPluginCapabilityType>(Source.Type);
			Capability.Description = Source.Description;
			Capability.Reference = Source.Reference;
		}
		return Listing;
	}

	FAgentPluginCapabilityDetailsResult BuildCapabilityDetails(const UE::AgentCapability::FDiscoverySettings& Settings, const TArray<FString>& CapabilityIds, TFunction<bool()>&& IsCanceled)
	{
		UE::AgentCapability::FCapabilityDetailsResult Discovered = UE::AgentCapability::BuildCapabilityDetails(Settings, CapabilityIds, MoveTemp(IsCanceled));
		FAgentPluginCapabilityDetailsResult Result;
		Result.Warnings = MoveTemp(Discovered.Warnings);
		for (auto& Pair : Discovered.Capabilities)
		{
			FAgentPluginCapabilityDetails& Details = Result.Capabilities.Add(Pair.Key);
			Details.Type = static_cast<EAgentPluginCapabilityType>(Pair.Value.Type);
			Details.Reference = MoveTemp(Pair.Value.Reference);
			Details.Instructions = MoveTemp(Pair.Value.Instructions);
			Details.SourceDirectory = MoveTemp(Pair.Value.SourceDirectory);
			Details.SourceFile = MoveTemp(Pair.Value.SourceFile);
		}
		return Result;
	}

}

bool UToolCallAsyncResultAgentPluginCapabilityList::SetValue(const FAgentPluginCapabilityListResult& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(FAgentPluginCapabilityListResult(InValue), Value);
}

bool UToolCallAsyncResultAgentPluginCapabilityDetails::SetValue(const FAgentPluginCapabilityDetailsResult& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(FAgentPluginCapabilityDetailsResult(InValue), Value);
}

UToolCallAsyncResultAgentPluginCapabilityList* UAgentPluginToolset::ListCapabilities()
{
	using namespace UE::AsyncFunctionResult;

	UE::AgentCapability::FDiscoverySettings Settings = UE::AgentPluginToolset::Private::CaptureDiscoverySettings();
	TSharedPtr<UE::AgentPluginToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> TrackedWork = UE::AgentPluginToolset::Private::BeginTrackedAsyncWork();
	if (!TrackedWork.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultAgentPluginCapabilityList>(TEXT("Capability discovery is shutting down."));
	}
	UToolCallAsyncResultAgentPluginCapabilityList* Result = NewObject<UToolCallAsyncResultAgentPluginCapabilityList>();
	// Move the final strong result reference to the game-thread completion before the worker releases its tracker.
	TSharedPtr<TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityList>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityList>, ESPMode::ThreadSafe>(Result);
	UE::AgentPluginToolset::Private::ScheduleCapabilityDiscoveryTimeout(TrackedWork.ToSharedRef(), *Result);
	Async(EAsyncExecution::ThreadPool, [Settings = MoveTemp(Settings), StrongResult = MoveTemp(StrongResult), TrackedWork = MoveTemp(TrackedWork)]() mutable
	{
		if (StrongResult->Get()->IsCanceled() || TrackedWork->IsCancellationRequested())
		{
			AsyncTask(ENamedThreads::GameThread, [StrongResult = MoveTemp(StrongResult), TrackedWork]()
			{
				if (!StrongResult->Get()->bIsComplete)
				{
					StrongResult->Get()->SetError(TEXT("Capability discovery was canceled."));
				}
			});
			return;
		}
		FAgentPluginCapabilityListResult Listing = UE::AgentPluginToolset::Private::BuildCapabilityListing(Settings, [StrongResult, TrackedWork]() { return StrongResult->Get()->IsCanceled() || TrackedWork->IsCancellationRequested(); });
		AsyncTask(ENamedThreads::GameThread, [StrongResult = MoveTemp(StrongResult), TrackedWork, Listing = MoveTemp(Listing)]() mutable
		{
			if (StrongResult->Get()->bIsComplete)
			{
				return;
			}
			if (StrongResult->Get()->IsCanceled() || TrackedWork->IsCancellationRequested())
			{
				StrongResult->Get()->SetError(TEXT("Capability discovery was canceled."));
				return;
			}
			StrongResult->Get()->SetValue(Listing);
		});
	});
	return Result;
}

UToolCallAsyncResultAgentPluginCapabilityDetails* UAgentPluginToolset::GetCapabilities(const TArray<FString>& CapabilityIds)
{
	UToolCallAsyncResultAgentPluginCapabilityDetails* Result = NewObject<UToolCallAsyncResultAgentPluginCapabilityDetails>();
	if (CapabilityIds.IsEmpty())
	{
		Result->SetValue(FAgentPluginCapabilityDetailsResult());
		return Result;
	}
	if (CapabilityIds.Num() > UE::AgentCapability::MaximumCapabilityCount)
	{
		Result->SetError(FString::Printf(TEXT("CapabilityIds must contain at most %d entries."), UE::AgentCapability::MaximumCapabilityCount));
		return Result;
	}
	UE::AgentCapability::FDiscoverySettings Settings = UE::AgentPluginToolset::Private::CaptureDiscoverySettings();
	// Move the final strong result reference to the game-thread completion before the worker releases its tracker.
	TSharedPtr<TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityDetails>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityDetails>, ESPMode::ThreadSafe>(Result);
	TSharedPtr<UE::AgentPluginToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> TrackedWork = UE::AgentPluginToolset::Private::BeginTrackedAsyncWork();
	if (!TrackedWork.IsValid())
	{
		Result->SetError(TEXT("Capability discovery is shutting down."));
		return Result;
	}
	UE::AgentPluginToolset::Private::ScheduleCapabilityDiscoveryTimeout(TrackedWork.ToSharedRef(), *Result);
	Async(EAsyncExecution::ThreadPool, [CapabilityIds, Settings = MoveTemp(Settings), StrongResult = MoveTemp(StrongResult), TrackedWork = MoveTemp(TrackedWork)]() mutable
	{
		if (StrongResult->Get()->IsCanceled() || TrackedWork->IsCancellationRequested())
		{
			AsyncTask(ENamedThreads::GameThread, [StrongResult = MoveTemp(StrongResult), TrackedWork]()
			{
				if (!StrongResult->Get()->bIsComplete)
				{
					StrongResult->Get()->SetError(TEXT("Capability discovery was canceled."));
				}
			});
			return;
		}
		FAgentPluginCapabilityDetailsResult Capabilities = UE::AgentPluginToolset::Private::BuildCapabilityDetails(Settings, CapabilityIds, [StrongResult, TrackedWork]() { return StrongResult->Get()->IsCanceled() || TrackedWork->IsCancellationRequested(); });
		AsyncTask(ENamedThreads::GameThread, [StrongResult = MoveTemp(StrongResult), TrackedWork, Capabilities = MoveTemp(Capabilities)]() mutable
		{
			if (StrongResult->Get()->bIsComplete)
			{
				return;
			}
			if (StrongResult->Get()->IsCanceled() || TrackedWork->IsCancellationRequested())
			{
				StrongResult->Get()->SetError(TEXT("Capability discovery was canceled."));
				return;
			}
			StrongResult->Get()->SetValue(Capabilities);
		});
	});
	return Result;
}

void UAgentPluginToolset::SetApplicationAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories)
{
	TArray<FString> Normalized = NormalizeAgentPluginDirectories(AgentPluginDirectories);
	FScopeLock Lock(&UE::AgentPluginToolset::Private::GetAgentPluginDirectoriesLock());
	UE::AgentPluginToolset::Private::GetApplicationAgentPluginDirectoriesStorage() = MoveTemp(Normalized);
}

TArray<FString> UAgentPluginToolset::GetApplicationAgentPluginDirectories()
{
	FScopeLock Lock(&UE::AgentPluginToolset::Private::GetAgentPluginDirectoriesLock());
	return UE::AgentPluginToolset::Private::GetApplicationAgentPluginDirectoriesStorage();
}

TArray<FString> UAgentPluginToolset::NormalizeAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories)
{
	return UE::AgentCapability::NormalizeAgentPluginDirectories(AgentPluginDirectories);
}

UE::AgentPluginToolset::FAgentPluginDirectoryPreview UAgentPluginToolset::PreviewAgentPluginDirectory(const FString& AgentPluginDirectory, TFunction<bool()>&& IsCanceled)
{
	UE::AgentCapability::FDirectoryPreview Discovered = UE::AgentCapability::PreviewAgentPluginDirectory(AgentPluginDirectory, MoveTemp(IsCanceled));
	UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview;
	Preview.bDirectoryExists = Discovered.bDirectoryExists;
	Preview.PluginName = MoveTemp(Discovered.PluginName);
	Preview.PluginDescription = MoveTemp(Discovered.PluginDescription);
	Preview.SkillsDirectory = MoveTemp(Discovered.SkillsDirectory);
	Preview.AgentsDirectory = MoveTemp(Discovered.AgentsDirectory);
	Preview.Warnings = MoveTemp(Discovered.Warnings);
	for (UE::AgentCapability::FManifestSummary& Source : Discovered.Manifests)
	{
		UE::AgentPluginToolset::FAgentPluginManifestSummary& Manifest = Preview.Manifests.AddDefaulted_GetRef();
		Manifest.Source = MoveTemp(Source.Source);
		Manifest.FilePath = MoveTemp(Source.FilePath);
		Manifest.PluginName = MoveTemp(Source.PluginName);
		Manifest.Status = static_cast<UE::AgentPluginToolset::EAgentPluginManifestStatus>(Source.Status);
	}
	for (UE::AgentCapability::FCapabilitySummary& Source : Discovered.Skills)
	{
		Preview.Skills.Add({ MoveTemp(Source.Id), MoveTemp(Source.Reference), MoveTemp(Source.Description) });
	}
	for (UE::AgentCapability::FCapabilitySummary& Source : Discovered.Agents)
	{
		Preview.Agents.Add({ MoveTemp(Source.Id), MoveTemp(Source.Reference), MoveTemp(Source.Description) });
	}
	return Preview;
}

bool UAgentPluginToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
