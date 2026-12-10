// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LoreSourceControlSchema.h"
#include "LoreSourceControlNotification.h"
#include "ISourceControlOperation.h"
#include "ISourceControlProvider.h"
#include "Containers/Ticker.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadSafeBool.h"

class FLoreSourceControlState;

enum class ECheckoutState : uint8
{
	/** The file is not at the latest revision */
	NotCurrent = 1,

	/** The file is checked out, exclusively, by someone else */
	LockedByOther = 2,

	/** The file is checked out, exclusively, by current user */
	LockedBySelf = 4,
};

ENUM_CLASS_FLAGS(ECheckoutState)

/* General interface for a checkout status handler*/
class ILoreCheckoutStatusHandler
{
public:
	/**
	 * Invalidates the cache contents.
	 */
	virtual void Invalidate(const TArray<FLoreSourceControlState>& States) = 0;

	/**
	 * Checks if a single file can be checked out, optionally returning the state for detailed inspection.
	 * @return false if the file cannot be checked out.
	 */
	virtual bool CanCheckout(const FString& Filename, ECheckoutState* OutState = nullptr) = 0;

	/**
	 * Checks if a set of files can be checked out, optionally returning the states for detailed inspection.
	 * @return false if any of the files cannot be checked out.
	 */
	virtual bool CanCheckout(const TArray<FString>& Files, TArray<ECheckoutState>* OutStates = nullptr) = 0;

public:

	virtual ~ILoreCheckoutStatusHandler() = default;
};

/* A nexus notification event handler */
class FLoreSourceControlCheckoutStatusNotificationHandler
	: public ILoreCheckoutStatusHandler
	, public FRunnable
	, public TSharedFromThis<FLoreSourceControlCheckoutStatusNotificationHandler>
{
public:
	FLoreSourceControlCheckoutStatusNotificationHandler(const FString& InLoreRepositoryRoot);
	~FLoreSourceControlCheckoutStatusNotificationHandler();

	/* ILoreCheckoutStatusHandler implementation */
	virtual void Invalidate(const TArray<FLoreSourceControlState>& States) override;
	virtual bool CanCheckout(const FString& Filename, ECheckoutState* OutState = nullptr) override;
	virtual bool CanCheckout(const TArray<FString>& Files, TArray<ECheckoutState>* OutStates = nullptr) override;

	/* FRunnable inheritance */
	virtual bool Init() override;
	virtual uint32 Run() override;
	virtual void Exit() override;
	virtual void Stop() override;

	void BindDelegates();

private:
	void UnsubscribedHandler(const FString& InRepositoryRoot, const FLoreEventUnsubscribedData& InEventData);
	void BranchPushedHandler(const FString& InRepositoryRoot, const FLoreEventBranchPushedData& InEventData);
	void ResourceLockedHandler(const FString& InRepositoryRoot, const FLoreEventResourceLockedData& InEventData);
	void ResourceUnlockedHandler(const FString& InRepositoryRoot, const FLoreEventResourceUnlockedData& InEventData);
	void UpdateCache(const TSet<FString>& InLockedByYou, const TSet<FString>& InLockedByOther, const TSet<FString>& InNotCurrent);
	void UpdateCache(const FLoreEventResourceLockedData& InEventData);
	void UpdateCache(const FLoreEventResourceUnlockedData& InEventData);
	void UpdateCache(const TArray<FSourceControlStateRef>& InStates);
	void UpdateState(const TArray<FString>& InFilenames);

	bool DispatchUpdateStatus(float);

	FString Identifier;
	FString LoreRepositoryRoot;

	FDateTime TimeNextRetry;

	FCriticalSection Lock;

	FCriticalSection CacheLock;
	TMap<FString, ECheckoutState> CheckoutStatesCache;
	TSet<FString> BatchCache;

	FThreadSafeBool bRunning;
	FThreadSafeBool bStopRequested;
	FThreadSafeBool bPopulated;
	FThreadSafeBool bSubscribed;
};

/** A cache that supports multiple repository roots. */
class FLoreSourceControlCheckoutStatusCache
{
public:
	FLoreSourceControlCheckoutStatusCache();
	~FLoreSourceControlCheckoutStatusCache();

public:

	/**
	 * Ensures the cache contents for the given repository will be maintained.
	 * It's recommended to call this on project open.
	 */
	void Ensure(const FString& LoreRepositoryRoot);

	/**
	 * Invalidates the cache contents for a specific RepositoryRoot.
	 */
	void Invalidate(const FString& LoreRepositoryRoot, const TArray<FLoreSourceControlState>& States = TArray<FLoreSourceControlState>());

	/**
	 * Destroys the cache contents, optionally for a specific RepositoryRoot.
	 */
	void Destroy(const FString& LoreRepositoryRoot = FString());

	/**
	 * Checks if a single file can be checked out, optionally returning the state for detailed inspection.
	 * @return false if the file cannot be checked out.
	 */
	bool CanCheckout(const FString& LoreRepositoryRoot, const FString& Filename, ECheckoutState* OutState = nullptr);

	/**
	 * Checks if a set of files can be checked out, optionally returning the states for detailed inspection.
	 * @return false if any of the files cannot be checked out.
	 */
	bool CanCheckout(const FString& LoreRepositoryRoot, const TArray<FString>& Files, TArray<ECheckoutState>* OutStates = nullptr);

private:
	FCriticalSection Lock;
	TMap<FString, TSharedPtr<ILoreCheckoutStatusHandler>> CheckoutStatusHandlers;
	TMap<FString, TUniquePtr<FRunnableThread>> CheckoutStatusHandlerThreads;
};
