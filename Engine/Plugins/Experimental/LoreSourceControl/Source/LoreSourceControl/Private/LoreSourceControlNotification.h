// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "Delegates/Delegate.h"

struct FLoreEventUnsubscribedData
{
};

struct FLoreEventBranchCreatedData
{
	FString Branch;
};

struct FLoreEventBranchDeletedData
{
	FString Branch;
};

struct FLoreEventBranchPushedData
{
	FString UserId;
	FString Branch;
	FString Revision;
	uint64 RevisionNumber;
};

struct FLoreEventResourceLockedData
{
	FString UserId;
	FString Branch;
	TArray<FString> Resources;
};

struct FLoreEventResourceUnlockedData
{
	FString UserId;
	FString Branch;
	TArray<FString> Resources;
};

class FLoreSourceControlNotification;

DECLARE_EVENT_TwoParams(FLoreSourceControlNotification, FLoreEventUnsubscribed,
						const FString& /*RepositoryRoot*/, const FLoreEventUnsubscribedData& /*EventData*/);
DECLARE_EVENT_TwoParams(FLoreSourceControlNotification, FLoreEventBranchCreated,
						const FString& /*RepositoryRoot*/, const FLoreEventBranchCreatedData& /*EventData*/);
DECLARE_EVENT_TwoParams(FLoreSourceControlNotification, FLoreEventBranchDeleted,
						const FString& /*RepositoryRoot*/, const FLoreEventBranchDeletedData& /*EventData*/);
DECLARE_EVENT_TwoParams(FLoreSourceControlNotification, FLoreEventBranchPushed,
						const FString& /*RepositoryRoot*/, const FLoreEventBranchPushedData& /*EventData*/);
DECLARE_EVENT_TwoParams(FLoreSourceControlNotification, FLoreEventResourceLocked,
						const FString& /*RepositoryRoot*/, const FLoreEventResourceLockedData& /*EventData*/);
DECLARE_EVENT_TwoParams(FLoreSourceControlNotification, FLoreEventResourceUnlocked,
						const FString& /*RepositoryRoot*/, const FLoreEventResourceUnlockedData& /*EventData*/);

class FLoreSourceControlNotification
{
public:
	/** Listen to unsubscribe events */
	FLoreEventUnsubscribed& OnUnsubscribed()
	{
		return OnUnsubscribedDelegate;
	}

	/** Listen to branch created events on the given stream */
	FLoreEventBranchCreated& OnBranchCreated()
	{
		return OnBranchCreatedDelegate;
	}

	/** Listen to branch deleted events on the given stream */
	FLoreEventBranchDeleted& OnBranchDeleted()
	{
		return OnBranchDeletedDelegate;
	}

	/** Listen to branch pushed events on the given stream */
	FLoreEventBranchPushed& OnBranchPushed()
	{
		return OnBranchPushedDelegate;
	}

	/** Listen to resource locked events on the given stream */
	FLoreEventResourceLocked& OnResourceLocked()
	{
		return OnResourceLockedDelegate;
	}

	/** Listen to resource unlocked events on the given stream */
	FLoreEventResourceUnlocked& OnResourceUnlocked()
	{
		return OnResourceUnlockedDelegate;
	}

private:
	FLoreEventUnsubscribed OnUnsubscribedDelegate;
	FLoreEventBranchCreated OnBranchCreatedDelegate;
	FLoreEventBranchDeleted OnBranchDeletedDelegate;
	FLoreEventBranchPushed OnBranchPushedDelegate;
	FLoreEventResourceLocked OnResourceLockedDelegate;
	FLoreEventResourceUnlocked OnResourceUnlockedDelegate;
};
