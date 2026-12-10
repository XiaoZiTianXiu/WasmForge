// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlCheckoutStatusCache.h"
#include "Async/Async.h"
#include "HAL/PlatformProcess.h"
#include "ISourceControlModule.h"
#include "SourceControlFileStatusMonitor.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/Timespan.h"
#include "LoreSourceControlCVars.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlProvider.h"
#include "LoreSourceControlPrivateOperations.h"
#include "LoreSourceControlAPI.h"
#include "LoreSourceControlCached.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreCheckoutStatusCache, Log, All);

/// <summary>
/// Helper function to serialize a checkout state change.
/// </summary>
static FString SerializeCheckoutState(ECheckoutState State)
{
	TStringBuilder<256> Flags;
	if (EnumHasAllFlags(State, ECheckoutState::NotCurrent))
	{
		Flags.Append(TEXT("NotCurrent|"));
	}
	if (EnumHasAllFlags(State, ECheckoutState::LockedByOther))
	{
		Flags.Append(TEXT("LockedByOther|"));
	}
	if (EnumHasAllFlags(State, ECheckoutState::LockedBySelf))
	{
		Flags.Append(TEXT("LockedBySelf|"));
	}

	FString Serialized = Flags.ToString();
	if (Serialized.Len() > 0)
	{
		return Serialized.LeftChop(1);
	}
	else
	{
		return TEXT("None");
	}
}


/*
 * FUnrealRevisionNotificationHandler implementation
 */

FLoreSourceControlCheckoutStatusNotificationHandler::FLoreSourceControlCheckoutStatusNotificationHandler(const FString& InLoreRepositoryRoot)
	: Identifier(FPaths::GetBaseFilename(InLoreRepositoryRoot))
	, LoreRepositoryRoot(InLoreRepositoryRoot)
	, bRunning(false)
	, bStopRequested(false)
	, bPopulated(false)
	, bSubscribed(false)
{}

FLoreSourceControlCheckoutStatusNotificationHandler::~FLoreSourceControlCheckoutStatusNotificationHandler()
{
	FLoreSourceControlModule::Get().GetNotification().OnUnsubscribed().RemoveAll(this);
	FLoreSourceControlModule::Get().GetNotification().OnBranchPushed().RemoveAll(this);
	FLoreSourceControlModule::Get().GetNotification().OnResourceLocked().RemoveAll(this);
	FLoreSourceControlModule::Get().GetNotification().OnResourceUnlocked().RemoveAll(this);
}

void FLoreSourceControlCheckoutStatusNotificationHandler::Invalidate(const TArray<FLoreSourceControlState>& States)
{
	FScopeLock ScopeLock(&CacheLock);

	for (auto& State : States)
	{
		ECheckoutState NewState = ECheckoutState();

		if (State.IsSourceControlled() && !State.IsCurrent())
		{
			NewState |= ECheckoutState::NotCurrent;
		}
		if (State.IsCheckedOut())
		{
			NewState |= ECheckoutState::LockedBySelf;
		}
		if (State.IsCheckedOutOther())
		{
			NewState |= ECheckoutState::LockedByOther;
		}

		if (NewState != ECheckoutState())
		{
			CheckoutStatesCache.Emplace(State.GetFilename(), NewState);
		}
		else
		{
			CheckoutStatesCache.Remove(State.GetFilename());
		}
	}
}

bool FLoreSourceControlCheckoutStatusNotificationHandler::CanCheckout(const FString& Filename,
																		  ECheckoutState* OutState)
{
	if (OutState != nullptr)
	{
		*OutState = ECheckoutState();
	}

	if (!bPopulated)
	{
		return true;
	}

	FScopeLock ScopeLock(&CacheLock);

	ECheckoutState* State = CheckoutStatesCache.Find(Filename);
	if (State != nullptr)
	{
		if (OutState != nullptr)
		{
			*OutState = *State;
		}

		if (EnumHasAnyFlags(*State, ECheckoutState::LockedByOther)) 
		{
			return false;
		}
		if (EnumHasAnyFlags(*State, ECheckoutState::NotCurrent))
		{
			return false;
		}
	}

	return true;
}

bool FLoreSourceControlCheckoutStatusNotificationHandler::CanCheckout(const TArray<FString>& Files,
																		  TArray<ECheckoutState>* OutStates)
{
	if (OutStates != nullptr)
	{
		OutStates->SetNum(Files.Num());
	}

	if (!bPopulated)
	{
		return true;
	}

	FScopeLock ScopeLock(&CacheLock);

	bool bCanCheckoutAll = true;
	int32 Index = 0;
	for (const FString& Filename : Files)
	{
		ECheckoutState* State = CheckoutStatesCache.Find(Filename);
		if (State != nullptr)
		{
			if (OutStates != nullptr)
			{
				(*OutStates)[Index] = *State;
			}

			if (EnumHasAnyFlags(*State, ECheckoutState::LockedByOther))
			{
				bCanCheckoutAll = false;
			}
			if (EnumHasAnyFlags(*State, ECheckoutState::NotCurrent))
			{
				bCanCheckoutAll = false;
			}
		}

		++Index;
	}

	return bCanCheckoutAll;
}

bool FLoreSourceControlCheckoutStatusNotificationHandler::Init()
{
	TimeNextRetry = FDateTime::Now();
	return true;
}

uint32 FLoreSourceControlCheckoutStatusNotificationHandler::Run()
{
	UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "NotificationHandler(%ls) is started.", *Identifier);

	bRunning = true;

	do
	{
		if (FDateTime::Now() >= TimeNextRetry)
		{
			FLoreSourceControlModule& LoreSourceControlModule = FLoreSourceControlModule::Get();
			const bool bLoreEnabled = LoreSourceControlModule.GetProvider().IsEnabled();
			const bool bLoreAvailable = LoreSourceControlModule.GetProvider().IsAvailable();
			const bool bLoreRepositoryCreated = !LoreSourceControlCached::GetBranchHeadIdRemote(LoreRepositoryRoot).IsEmpty();
			const bool bLoreInteractive = (!FApp::IsUnattended() && !IsRunningCommandlet());

			if (!bLoreEnabled || !bLoreAvailable || !bLoreRepositoryCreated || !bLoreInteractive)
			{
				TimeNextRetry = FMath::Max(TimeNextRetry, FDateTime::Now() + FTimespan::FromSeconds(5.));
			}
			else
			{
				if (!bPopulated)
				{
					TSet<FString> LockedByYou;
					TSet<FString> LockedByOther;
					TSet<FString> NotCurrent;

					const FString& LocalBranch = LoreSourceControlCached::GetLocalBranchName(LoreRepositoryRoot);

					const bool bSuccessLock = LoreSourceControlAPI::RunLockFileStatus(LoreRepositoryRoot, LocalBranch, LockedByYou, LockedByOther);
					const bool bSuccessHead = LoreSourceControlAPI::RunFileHeadStatus(LoreRepositoryRoot, NotCurrent);
					if (!bSuccessLock || !bSuccessHead)
					{
						TimeNextRetry = FDateTime::Now() + FTimespan::FromSeconds(60.);

						UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "NotificationHandler(%ls) failed to populate.", *Identifier)
					}
					else
					{
						bPopulated = true;
						UpdateCache(LockedByYou, LockedByOther, NotCurrent);

						// The project wide lock / head statuses need to be known by the editor as well.
						TSet<FString> Filenames;
						Filenames.Append(LockedByYou);
						Filenames.Append(LockedByOther);
						Filenames.Append(NotCurrent);
						if (Filenames.Num() > 0)
						{
							AsyncTask(ENamedThreads::GameThread,
								[Filenames = Filenames.Array()]()
								{
									TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> Operation = ISourceControlOperation::Create<FUpdateStatus>();
									Operation->SetForceUpdate(true);

									FLoreSourceControlModule::Get().GetProvider().Execute(Operation, Filenames, EConcurrency::Asynchronous);
								}
							);
						}
					}
				}

				if (bPopulated && !bSubscribed)
				{
					Lock.Lock();
					{
						const bool bSubscribe = !bSubscribed.AtomicSet(true);
						if (bSubscribe)
						{
							LoreSourceControlAPI::RunSubscribeAsync(LoreRepositoryRoot);
						}
					}
					Lock.Unlock();
				}
			}
		}

		FPlatformProcess::SleepNoStats(static_cast<float>(0.1f));
	}
	while (!bStopRequested && !IsEngineExitRequested());

	return 0;
}

bool FLoreSourceControlCheckoutStatusNotificationHandler::DispatchUpdateStatus(float)
{
	check(IsInGameThread());

	// Don't bother if there's nothing to do.
	if (BatchCache.Num() == 0)
	{
		return true;
	}

	// Don't query source control if not enabled or availabe.
	FLoreSourceControlModule& LoreSourceControlModule = FLoreSourceControlModule::Get();
	const bool bLoreEnabled = LoreSourceControlModule.GetProvider().IsEnabled();
	const bool bLoreAvailable = LoreSourceControlModule.GetProvider().IsAvailable();
	if (!bLoreEnabled || !bLoreAvailable)
	{
		return true;
	}

	TArray<FString> FilesToDispatch;

	CacheLock.Lock();
	{
		FilesToDispatch = BatchCache.Array();

		BatchCache.Empty();
	}
	CacheLock.Unlock();

	// Update their source control state.
	auto Operation = ISourceControlOperation::Create<FUpdateStatus>();
	Operation->SetForceUpdate(true);

	LoreSourceControlModule.GetProvider().Execute(Operation, FilesToDispatch, EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSPLambda(this,
			[Filenames = FilesToDispatch, Handler = AsShared()](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
			{
				// Upon completion, update cache.
				if (InResult == ECommandResult::Succeeded)
				{
					if (FLoreSourceControlModule* LoreSourceControlModule = FLoreSourceControlModule::TryGet())
					{
						TArray<FSourceControlStateRef> States;
						if (LoreSourceControlModule->GetProvider().GetState(Filenames, States, EStateCacheUsage::Use) == ECommandResult::Succeeded)
						{
							Handler->UpdateCache(States);
						}
					}
				}
			}
		)
	);

	return true;
}

void FLoreSourceControlCheckoutStatusNotificationHandler::Exit()
{
	Lock.Lock();
	{
		const bool bUnsubscribe = bSubscribed.AtomicSet(false);
		if (bUnsubscribe)
		{
			TArray<FString> Messages;
			TArray<FString> Warnings;
			TArray<FString> Errors;

			LoreSourceControlAPI::RunUnsubscribe(LoreRepositoryRoot, Messages, Warnings, Errors);
		}
	}
	Lock.Unlock();

	bRunning = false;
}

void FLoreSourceControlCheckoutStatusNotificationHandler::Stop()
{
	if (bRunning)
	{
		UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "NotificationHandler(%ls) is requested to stop.", *Identifier);

		bStopRequested = true;

		while (bRunning)
		{
			FPlatformProcess::SleepNoStats(0.01f);
		}
	}

	UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "NotificationHandler(%ls) is stopped.", *Identifier);
}

void FLoreSourceControlCheckoutStatusNotificationHandler::BindDelegates()
{
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(this, &FLoreSourceControlCheckoutStatusNotificationHandler::DispatchUpdateStatus), 0.2f
	);

	FLoreSourceControlModule::Get().GetNotification().OnUnsubscribed().AddSP(
		this, &FLoreSourceControlCheckoutStatusNotificationHandler::UnsubscribedHandler);

	FLoreSourceControlModule::Get().GetNotification().OnBranchPushed().AddSP(
		this, &FLoreSourceControlCheckoutStatusNotificationHandler::BranchPushedHandler);

	FLoreSourceControlModule::Get().GetNotification().OnResourceLocked().AddSP(
		this, &FLoreSourceControlCheckoutStatusNotificationHandler::ResourceLockedHandler);

	FLoreSourceControlModule::Get().GetNotification().OnResourceUnlocked().AddSP(
		this, &FLoreSourceControlCheckoutStatusNotificationHandler::ResourceUnlockedHandler);
}

void FLoreSourceControlCheckoutStatusNotificationHandler::UnsubscribedHandler(
	const FString& InRepositoryRoot, const FLoreEventUnsubscribedData& InEventData)
{
	check(IsInGameThread());

	UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "Received Unsubscribed.");

	Lock.Lock();
	{
		bool bUnsubscribe = bSubscribed.AtomicSet(false);
		if (bUnsubscribe)
		{
			TArray<FString> Messages;
			TArray<FString> Warnings;
			TArray<FString> Errors;

			LoreSourceControlAPI::RunUnsubscribe(LoreRepositoryRoot, Messages, Warnings, Errors);
		}
	}
	Lock.Unlock();

	TimeNextRetry = FDateTime::Now() + FTimespan::FromSeconds(60.);
}

void FLoreSourceControlCheckoutStatusNotificationHandler::BranchPushedHandler(
	const FString& InRepositoryRoot, const FLoreEventBranchPushedData& InEventData)
{
	check(IsInGameThread());

	UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "Received BranchPushedData: UserId %ls - Branch %ls - Revision %ls - RevisionNumber %llu.", *InEventData.UserId, *InEventData.Branch, *InEventData.Revision, InEventData.RevisionNumber);

	const FString& EventBranchId = InEventData.Branch;
	const FString& LocalBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
	if (EventBranchId != LocalBranchId) // The push happened on a different branch.
	{
		return;
	}

	const bool bLoreEnabled = FLoreSourceControlModule::Get().GetProvider().IsEnabled();
	const bool bLoreAvailable = FLoreSourceControlModule::Get().GetProvider().IsAvailable();
	if (!bLoreEnabled || !bLoreAvailable)
	{
		return;
	}

	const bool bYours = (InEventData.UserId == LoreSourceControlCached::GetUserId()) && (InEventData.UserId != FString());
	FLoreSourceControlModule::Get().OnNewSnapshot().Broadcast(bYours);

	const FString& EventUserId = InEventData.UserId;
	const FString& LocalUserId = LoreSourceControlCached::GetUserId();
	if (EventUserId != LocalUserId) // SCC operations update file state for action triggered by current user and user can only be logged into one editor at a time.
	{
		TSharedRef<FLoreGetSnapshotFileList> Operation = ISourceControlOperation::Create<FLoreGetSnapshotFileList>();
		Operation->SetTargetSnapshot(FString(InEventData.Revision));
		Operation->SetTargetMetadataRequested(false);

		FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>(), EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateSPLambda(AsShared(),
				[Handler = AsShared(), RepositoryRoot = InRepositoryRoot](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
				{
					const TArray<FLoreSourceControlAssetRef> Assets = StaticCastSharedRef<FLoreGetSnapshotFileList>(InOperation)->GetAssetsList();
					if (Assets.Num() > 0)
					{
						TArray<FString> Filenames;
						Filenames.Reserve(Assets.Num());

						for (const FLoreSourceControlAssetRef& Asset : Assets)
						{
							const FString AbsolutePath = FPaths::Combine(RepositoryRoot, Asset->FilePath);
							Filenames.Emplace(AbsolutePath);
						}

						Handler->UpdateState(Filenames);
					}
				}
			)
		);
	}
}

void FLoreSourceControlCheckoutStatusNotificationHandler::ResourceLockedHandler(
	const FString& InRepositoryRoot, const FLoreEventResourceLockedData& InEventData)
{
	check(IsInGameThread());

	UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "Received ResourceLockedData: UserId %ls - %u Resource(s).", *InEventData.UserId, InEventData.Resources.Num());

	if (InEventData.Resources.IsEmpty())
	{
		return;
	}

	const FString& EventBranchId = InEventData.Branch;
	const FString& LocalBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
	if (EventBranchId != LocalBranchId) // The lock happened on a different branch.
	{
		return;
	}
	
	const bool bLoreEnabled = FLoreSourceControlModule::Get().GetProvider().IsEnabled();
	const bool bLoreAvailable = FLoreSourceControlModule::Get().GetProvider().IsAvailable();
	if (!bLoreEnabled || !bLoreAvailable)
	{
		// Re-connecting will repopulate the cache.
		return;
	}

	UpdateCache(InEventData);

	const FString& EventUserId = InEventData.UserId;
	const FString& LocalUserId = LoreSourceControlCached::GetUserId();
	if (EventUserId != LocalUserId) // SCC operations update file state for action triggered by current user and user can only be logged into one editor at a time.
	{
		const bool bAllowUpdateLocksInPlace = LoreSourceControlCVars::CVarLoreRevisionControlOptimizeLockStatus.GetValueOnGameThread();
		if (bAllowUpdateLocksInPlace)
		{
			FLoreSourceControlModule::Get().GetProvider().UpdateLockCache(InEventData.Resources, TArray<FString>(), InEventData.UserId);
		}
		else
		{
			UpdateState(InEventData.Resources);
		}
	}
}

void FLoreSourceControlCheckoutStatusNotificationHandler::ResourceUnlockedHandler(
	const FString& InRepositoryRoot, const FLoreEventResourceUnlockedData& InEventData)
{
	check(IsInGameThread());

	UE_LOGF(LogLoreCheckoutStatusCache, Verbose, "Received ResourceUnlockedData: UserId %ls - %u Resource(s).", *InEventData.UserId, InEventData.Resources.Num());

	if (InEventData.Resources.IsEmpty())
	{
		return;
	}

	const FString& EventBranchId = InEventData.Branch;
	const FString& LocalBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
	if (EventBranchId != LocalBranchId) // The unlock happened on a different branch.
	{
		return;
	}

	const bool bLoreEnabled = FLoreSourceControlModule::Get().GetProvider().IsEnabled();
	const bool bLoreAvailable = FLoreSourceControlModule::Get().GetProvider().IsAvailable();
	if (!bLoreEnabled || !bLoreAvailable)
	{
		// Re-connecting will repopulate the cache.
		return;
	}

	UpdateCache(InEventData);

	const FString& EventUserId = InEventData.UserId;
	const FString& LocalUserId = LoreSourceControlCached::GetUserId();
	if (EventUserId != LocalUserId) // SCC operations update file state for action triggered by current user and user can only be logged into one editor at a time.
	{
		const bool bAllowUpdateLocksInPlace = LoreSourceControlCVars::CVarLoreRevisionControlOptimizeLockStatus.GetValueOnGameThread();
		if (bAllowUpdateLocksInPlace)
		{
			FLoreSourceControlModule::Get().GetProvider().UpdateLockCache(TArray<FString>(), InEventData.Resources, InEventData.UserId);
		}
		else
		{
			UpdateState(InEventData.Resources);
		}
	}
}

void FLoreSourceControlCheckoutStatusNotificationHandler::UpdateCache(const TSet<FString>& InLockedByYou,
																		  const TSet<FString>& InLockedByOther,
																		  const TSet<FString>& InNotCurrent)
{
	FScopeLock ScopeLock(&CacheLock);

	const auto UpdateCacheState = [this](const TSet<FString>& Resources, ECheckoutState State) {
		for (const FString& Resource : Resources)
		{
			ECheckoutState* CachedState = CheckoutStatesCache.Find(Resource);
			if (CachedState == nullptr)
			{
				CachedState = &CheckoutStatesCache.Add(Resource, ECheckoutState());
			}

			*CachedState |= State;
		}
	};

	UpdateCacheState(InLockedByYou, ECheckoutState::LockedBySelf);
	UpdateCacheState(InLockedByOther, ECheckoutState::LockedByOther);
	UpdateCacheState(InNotCurrent, ECheckoutState::NotCurrent);
}

void FLoreSourceControlCheckoutStatusNotificationHandler::UpdateCache(
	const FLoreEventResourceLockedData& InEventData)
{
	const bool bLockedByYou = InEventData.UserId.Equals(LoreSourceControlCached::GetUserId());

	FScopeLock ScopeLock(&CacheLock);

	for (const FString& Resource : InEventData.Resources)
	{
		ECheckoutState* CachedState = CheckoutStatesCache.Find(Resource);
		if (CachedState == nullptr)
		{
			CachedState = &CheckoutStatesCache.Add(Resource, ECheckoutState());
		}

		if (bLockedByYou)
		{
			*CachedState |= ECheckoutState::LockedBySelf;
			*CachedState &= ~ECheckoutState::LockedByOther;
		}
		else
		{
			*CachedState |= ECheckoutState::LockedByOther;
			*CachedState &= ~ECheckoutState::LockedBySelf;
		}
	}
}

void FLoreSourceControlCheckoutStatusNotificationHandler::UpdateCache(
	const FLoreEventResourceUnlockedData& InEventData)
{
	FScopeLock ScopeLock(&CacheLock);

	for (const FString& Resource : InEventData.Resources)
	{
		ECheckoutState* CachedState = CheckoutStatesCache.Find(Resource);
		if (CachedState != nullptr)
		{
			*CachedState &= ~ECheckoutState::LockedBySelf;
			*CachedState &= ~ECheckoutState::LockedByOther;
		}
	}
}

void FLoreSourceControlCheckoutStatusNotificationHandler::UpdateCache(const TArray<FSourceControlStateRef>& InStates)
{
	FScopeLock ScopeLock(&CacheLock);

	for (auto& State : InStates)
	{
		ECheckoutState NewState = ECheckoutState();

		if (State->IsSourceControlled() && !State->IsCurrent())
		{
			NewState |= ECheckoutState::NotCurrent;
		}
		if (State->IsCheckedOut())
		{
			NewState |= ECheckoutState::LockedBySelf;
		}
		if (State->IsCheckedOutOther())
		{
			NewState |= ECheckoutState::LockedByOther;
		}

		if (NewState != ECheckoutState())
		{
			CheckoutStatesCache.Emplace(State->GetFilename(), NewState);
		}
		else
		{
			CheckoutStatesCache.Remove(State->GetFilename());
		}
	}
}

void FLoreSourceControlCheckoutStatusNotificationHandler::UpdateState(const TArray<FString>& InFilenames)
{
	FScopeLock ScopeLock(&CacheLock);

	BatchCache.Append(InFilenames);
}

/*
 * FLoreSourceControlCheckoutStatusCache implementation
 */

FLoreSourceControlCheckoutStatusCache::FLoreSourceControlCheckoutStatusCache()
{
}

FLoreSourceControlCheckoutStatusCache::~FLoreSourceControlCheckoutStatusCache()
{
	Destroy();
}

void FLoreSourceControlCheckoutStatusCache::Ensure(const FString& LoreRepositoryRoot)
{
	FScopeLock ScopeLock(&Lock);

	if (!CheckoutStatusHandlers.Contains(LoreRepositoryRoot))
	{
		TSharedPtr<FLoreSourceControlCheckoutStatusNotificationHandler> Handler =
			MakeShared<FLoreSourceControlCheckoutStatusNotificationHandler>(LoreRepositoryRoot);
		Handler->BindDelegates();

		CheckoutStatusHandlers.Add(LoreRepositoryRoot, Handler);

		FLoreSourceControlCheckoutStatusNotificationHandler* HandlerPtr =
			StaticCast<FLoreSourceControlCheckoutStatusNotificationHandler*>(
				CheckoutStatusHandlers[LoreRepositoryRoot].Get());

		const FString ThreadName = FString::Printf(TEXT("FLoreSourceControlCheckoutStatusCache_%s"), *LoreRepositoryRoot);

		TUniquePtr<FRunnableThread> RunnableThread(FRunnableThread::Create(HandlerPtr, *ThreadName, 0, TPri_BelowNormal));

		CheckoutStatusHandlerThreads.Add(LoreRepositoryRoot, MoveTemp(RunnableThread));
	}
}

void FLoreSourceControlCheckoutStatusCache::Invalidate(const FString& LoreRepositoryRoot, const TArray<FLoreSourceControlState>& States /* = TArray<FLoreSourceControlState>() */)
{
	FScopeLock ScopeLock(&Lock);

	if (TSharedPtr<ILoreCheckoutStatusHandler>* Poller = CheckoutStatusHandlers.Find(LoreRepositoryRoot))
	{
		(*Poller)->Invalidate(States);
	}
}

void FLoreSourceControlCheckoutStatusCache::Destroy(const FString& LoreRepositoryRoot /* = FString() */)
{
	FScopeLock ScopeLock(&Lock);

	if (LoreRepositoryRoot.IsEmpty())
	{
		for (auto& Entry : CheckoutStatusHandlerThreads)
		{
			Entry.Value->Kill(/*bShouldWait=*/true);
		}

		CheckoutStatusHandlerThreads.Empty();
		CheckoutStatusHandlers.Empty();
	}
	else
	{
		if (TUniquePtr<FRunnableThread>* Thread = CheckoutStatusHandlerThreads.Find(LoreRepositoryRoot))
		{
			(*Thread)->Kill(/*bShouldWait=*/true);
		}

		CheckoutStatusHandlerThreads.Remove(LoreRepositoryRoot);
		CheckoutStatusHandlers.Remove(LoreRepositoryRoot);
	}
}

bool FLoreSourceControlCheckoutStatusCache::CanCheckout(const FString& LoreRepositoryRoot, const FString& Filename, ECheckoutState* OutState /* = nullptr */)
{
	FScopeLock ScopeLock(&Lock);

	Ensure(LoreRepositoryRoot);

	if (TSharedPtr<ILoreCheckoutStatusHandler>* HandlerPtr = CheckoutStatusHandlers.Find(LoreRepositoryRoot))
	{
		return (*HandlerPtr)->CanCheckout(Filename, OutState);
	}

	return true;
}

bool FLoreSourceControlCheckoutStatusCache::CanCheckout(const FString& LoreRepositoryRoot, const TArray<FString>& Files, TArray<ECheckoutState>* OutStates /* = nullptr */)
{
	FScopeLock ScopeLock(&Lock);

	Ensure(LoreRepositoryRoot);

	if (TSharedPtr<ILoreCheckoutStatusHandler>* HandlerPtr = CheckoutStatusHandlers.Find(LoreRepositoryRoot))
	{
		return (*HandlerPtr)->CanCheckout(Files, OutStates);
	}

	return true;
}