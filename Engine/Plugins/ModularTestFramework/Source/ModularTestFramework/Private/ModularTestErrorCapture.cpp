// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestErrorCapture.h"

#if WITH_MODULAR_TEST_RUNNER

#include "Misc/CoreDelegates.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeLock.h"

std::atomic<FErrorLogCapture*> FErrorLogCapture::GActive{nullptr};

bool& FErrorLogCapture::InsideCaptureFlag()
{
	static thread_local bool bInsideCapture = false;

	return bInsideCapture;
}

FErrorLogCapture::FErrorLogCapture()
	: LogOutputDeviceCategory(TEXT("LogOutputDevice"))
{
	TArray<FString> ConfiguredErrorCategories;
	GConfig->GetArray(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("ErrorLogCategoriesToIgnore"), ConfiguredErrorCategories, GEngineIni);
	for (const FString& Category : ConfiguredErrorCategories)
	{
		IgnoredCategories.Add(FName(*Category));
	}

	GConfig->GetBool(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("bCaptureWarningLogs"), bCaptureWarningLogs, GEngineIni);

	FString BehaviorText;
	GConfig->GetString(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("SuppressedLogEventBehavior"), BehaviorText, GEngineIni);

	if (BehaviorText.Equals(TEXT("Warn"), ESearchCase::IgnoreCase))
	{
		SuppressedBehavior = EMTFSuppressedRecordBehavior::Warn;
	}
	else if (BehaviorText.Equals(TEXT("Error"), ESearchCase::IgnoreCase))
	{
		SuppressedBehavior = EMTFSuppressedRecordBehavior::Error;
	}

	TArray<FString> ConfiguredWarningCategories;
	GConfig->GetArray(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("WarningLogCategoriesToIgnore"), ConfiguredWarningCategories, GEngineIni);
	for (const FString& Category : ConfiguredWarningCategories)
	{
		WarningIgnoredCategories.Add(FName(*Category));
	}

	EnsureFailedHandle = FCoreDelegates::OnEnsureFailed.AddRaw(this, &FErrorLogCapture::HandleEnsureFailed);
}

FErrorLogCapture::~FErrorLogCapture()
{
	FCoreDelegates::OnEnsureFailed.Remove(EnsureFailedHandle);
	UnregisterActive(this);
	GLog->RemoveOutputDevice(this);
}

void FErrorLogCapture::BeginDeferredWindow(bool bTolerateIgnoreListedErrors)
{
	UE::TScopeLock Lock(DeferredLock);

	DeferredRecords.Reset();
	DeferredDroppedCount = 0;
	bDeferredTolerant.store(bTolerateIgnoreListedErrors, std::memory_order_relaxed);
	bDeferredWindowOpen.store(true, std::memory_order_release);
}

void FErrorLogCapture::DiscardDeferredWindow()
{
	bDeferredWindowOpen.store(false, std::memory_order_release);

	UE::TScopeLock Lock(DeferredLock);

	DeferredRecords.Reset();
	DeferredDroppedCount = 0;
}

TArray<FMTFDeferredLogRecord> FErrorLogCapture::DrainDeferredWindow(int32& OutDroppedCount)
{
	bDeferredWindowOpen.store(false, std::memory_order_release);

	UE::TScopeLock Lock(DeferredLock);

	OutDroppedCount = DeferredDroppedCount;
	DeferredDroppedCount = 0;
	return MoveTemp(DeferredRecords);
}

void FErrorLogCapture::TryDeferredCapture(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category)
{
	if (Verbosity != ELogVerbosity::Error || !bDeferredWindowOpen.load(std::memory_order_acquire))
	{
		return;
	}

	// Same exclusions the attributed path applies: the ensure floor owns LogOutputDevice, suspend
	// scopes mark framework-owned noise, and a tolerant window drops the ignore-listed categories.
	if (Category == LogOutputDeviceCategory)
	{
		return;
	}

	if (FrameworkSuspendCount.load(std::memory_order_relaxed) > 0 || TestSuspendCount.load(std::memory_order_relaxed) > 0)
	{
		return;
	}

	if (bDeferredTolerant.load(std::memory_order_relaxed) && IgnoredCategories.Contains(Category))
	{
		return;
	}

	AppendDeferredRecord(Category, Message);
}

void FErrorLogCapture::TryDeferredEnsureCapture(const FString& EnsureMessage)
{
	if (!bDeferredWindowOpen.load(std::memory_order_acquire))
	{
		return;
	}

	if (FrameworkSuspendCount.load(std::memory_order_relaxed) > 0 || TestSuspendCount.load(std::memory_order_relaxed) > 0)
	{
		return;
	}

	AppendDeferredRecord(NAME_None, *EnsureMessage);
}

void FErrorLogCapture::AppendDeferredRecord(const FName& Category, const TCHAR* Message)
{
	UE::TScopeLock Lock(DeferredLock);

	if (!bDeferredWindowOpen.load(std::memory_order_relaxed))
	{
		return;
	}

	if (DeferredRecords.Num() == MaxDeferredRecords)
	{
		// A failing phase logs its causes last, so the ring keeps the tail.
		DeferredRecords.RemoveAt(0);
		++DeferredDroppedCount;
	}

	DeferredRecords.Add({Category, Message});
}

void FErrorLogCapture::RegisterActive(FErrorLogCapture* Capture)
{
	GActive.store(Capture, std::memory_order_relaxed);
}

void FErrorLogCapture::UnregisterActive(FErrorLogCapture* Capture)
{
	FErrorLogCapture* Expected = Capture;
	GActive.compare_exchange_strong(Expected, nullptr, std::memory_order_relaxed);
}

void FErrorLogCapture::SuspendActive(EMTFSuppressionOwner Owner)
{
	FErrorLogCapture* Active = GActive.load(std::memory_order_relaxed);
	if (Active != nullptr)
	{
		Active->SuspendCapture(Owner);
	}
}

void FErrorLogCapture::ResumeActive(EMTFSuppressionOwner Owner)
{
	FErrorLogCapture* Active = GActive.load(std::memory_order_relaxed);
	if (Active != nullptr)
	{
		Active->ResumeCapture(Owner);
	}
}

#endif // WITH_MODULAR_TEST_RUNNER
