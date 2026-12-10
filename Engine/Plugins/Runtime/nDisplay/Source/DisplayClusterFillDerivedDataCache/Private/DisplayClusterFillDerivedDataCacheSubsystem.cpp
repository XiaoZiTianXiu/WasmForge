// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterFillDerivedDataCacheSubsystem.h"

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "DisplayClusterFillDerivedDataCacheLog.h"
#include "DisplayClusterFillDerivedDataCacheModule.h"
#include "DisplayClusterFillDerivedDataCacheWorker.h"
#include "DisplayClusterScriptErrors.h"
#include "Modules/ModuleManager.h"

namespace UE::DisplayClusterFillDerivedDataCache::Private
{
	FDisplayClusterFillDerivedDataCacheModule* GetModule()
	{
		return FModuleManager::GetModulePtr<FDisplayClusterFillDerivedDataCacheModule>(TEXT("DisplayClusterFillDerivedDataCache"));
	}
}

TArray<FString> UDisplayClusterFillDerivedDataCacheSubsystem::GetFillDerivedDataCachePlatforms()
{
	return FDisplayClusterFillDerivedDataCacheWorker::GetSupportedPlatforms();
}

UAsyncFunctionResultVoid* UDisplayClusterFillDerivedDataCacheSubsystem::FillDerivedDataCache(const TArray<FString>& Platforms)
{
	using namespace UE::DisplayClusterFillDerivedDataCache::Private;

	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>(this);
	if (Result == nullptr)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("FillDerivedDataCache: failed to create the result object"));
		return nullptr;
	}

	const TArray<FString> SupportedPlatforms = FDisplayClusterFillDerivedDataCacheWorker::GetSupportedPlatforms();

	TArray<FString> PlatformsToFill;
	for (const FString& Platform : Platforms)
	{
		const FString* SupportedPlatform = SupportedPlatforms.FindByPredicate([&Platform](const FString& Candidate)
		{
			return Candidate.Equals(Platform, ESearchCase::IgnoreCase);
		});

		if (SupportedPlatform == nullptr)
		{
			Result->SetError(FString::Printf(TEXT("'%s' is not a target platform of this project. Supported platforms: %s"),
				*Platform, *FString::Join(SupportedPlatforms, TEXT(", "))));
			return Result;
		}

		PlatformsToFill.AddUnique(*SupportedPlatform);
	}

	FDisplayClusterFillDerivedDataCacheModule* Module = GetModule();
	if (Module == nullptr)
	{
		Result->SetError(TEXT("The DisplayClusterFillDerivedDataCache module isn't loaded"));
		return Result;
	}

	if (Module->IsWorkerRunning())
	{
		Result->SetError(TEXT("A Fill Derived Data Cache run is already in progress. Wait for it, or stop it with CancelFillDerivedDataCache."));
		return Result;
	}

	TWeakObjectPtr<UDisplayClusterFillDerivedDataCacheSubsystem> WeakThis(this);
	TUniquePtr<FDisplayClusterFillDerivedDataCacheWorker> Worker = MakeUnique<FDisplayClusterFillDerivedDataCacheWorker>(PlatformsToFill,
		[WeakThis](int32 ReturnCode, bool bWasCancelled)
		{
			if (UDisplayClusterFillDerivedDataCacheSubsystem* This = WeakThis.Get())
			{
				This->OnFillCompleted(ReturnCode, bWasCancelled);
			}
		});

	if (!Module->StartWorker(MoveTemp(Worker)))
	{
		Result->SetError(TEXT("Failed to start the DerivedDataCache commandlet; see the Output Log"));
		return Result;
	}

	PendingResult = Result;
	CancellationWatchHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UDisplayClusterFillDerivedDataCacheSubsystem::TickCancellationWatch), 0.25f);

	return Result;
}

bool UDisplayClusterFillDerivedDataCacheSubsystem::IsFillDerivedDataCacheRunning()
{
	const FDisplayClusterFillDerivedDataCacheModule* Module = UE::DisplayClusterFillDerivedDataCache::Private::GetModule();
	return Module != nullptr && Module->IsWorkerRunning();
}

void UDisplayClusterFillDerivedDataCacheSubsystem::CancelFillDerivedDataCache()
{
	FDisplayClusterFillDerivedDataCacheModule* Module = UE::DisplayClusterFillDerivedDataCache::Private::GetModule();
	if (Module == nullptr || !Module->CancelWorker())
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("CancelFillDerivedDataCache: no Fill Derived Data Cache run is in progress"));
	}
}

void UDisplayClusterFillDerivedDataCacheSubsystem::Deinitialize()
{
	StopCancellationWatch();

	if (PendingResult)
	{
		if (FDisplayClusterFillDerivedDataCacheModule* Module = UE::DisplayClusterFillDerivedDataCache::Private::GetModule())
		{
			Module->CancelWorker();
		}

		PendingResult->SetError(TEXT("Fill Derived Data Cache was cancelled because the editor is shutting down"));
		PendingResult = nullptr;
	}

	Super::Deinitialize();
}

void UDisplayClusterFillDerivedDataCacheSubsystem::OnFillCompleted(int32 ReturnCode, bool bWasCancelled)
{
	StopCancellationWatch();

	UAsyncFunctionResultVoid* Result = PendingResult;
	PendingResult = nullptr;
	if (Result == nullptr)
	{
		return;
	}

	if (bWasCancelled)
	{
		Result->SetError(TEXT("Fill Derived Data Cache was cancelled"));
	}
	else if (ReturnCode != 0)
	{
		Result->SetError(FString::Printf(TEXT("DerivedDataCache commandlet exited with code %d"), ReturnCode));
	}
	else
	{
		Result->SetCompleted();
	}
}

bool UDisplayClusterFillDerivedDataCacheSubsystem::TickCancellationWatch(float DeltaTime)
{
	if (PendingResult == nullptr)
	{
		CancellationWatchHandle.Reset();
		return false;
	}

	if (PendingResult->IsCanceled())
	{
		UE_LOGF(LogDisplayClusterFillDerivedDataCache, Display, "The Fill Derived Data Cache call was cancelled; stopping the commandlet");
		if (FDisplayClusterFillDerivedDataCacheModule* Module = UE::DisplayClusterFillDerivedDataCache::Private::GetModule())
		{
			Module->CancelWorker();
		}

		// The worker reports completion (as cancelled) on a later tick
		CancellationWatchHandle.Reset();
		return false;
	}

	return true;
}

void UDisplayClusterFillDerivedDataCacheSubsystem::StopCancellationWatch()
{
	if (CancellationWatchHandle.IsValid())
	{
		FTSTicker::RemoveTicker(CancellationWatchHandle);
		CancellationWatchHandle.Reset();
	}
}
