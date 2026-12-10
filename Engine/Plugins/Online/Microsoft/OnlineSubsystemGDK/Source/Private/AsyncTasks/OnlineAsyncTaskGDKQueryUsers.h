// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManagerGDK.h"
#include "OnlineSubsystemGDKTypes.h"
#include "OnlineUserInterfaceGDK.h"
#include "OnlineError.h"

class FOnlineSubsystemGDK;

/**
 * Async Task to query the account details of a user
 */
class FOnlineAsyncTaskGDKQueryUsers
	: public FOnlineAsyncTaskGDK
{
public:
	FOnlineAsyncTaskGDKQueryUsers(FOnlineSubsystemGDK* InGDKSubsystem,
								   FGDKContextHandle InGDKContext,
								   const TArray<FUniqueNetIdRef>& InUsersToQuery,
								   int32 InLocalUserNum,
								   const FOnQueryUserInfoComplete& InDelegate);
	virtual ~FOnlineAsyncTaskGDKQueryUsers() = default;

	//~ Begin FOnlineAsyncItem Interface
	virtual FString ToString() const override { return TEXT("FOnlineAsyncTaskGDKQueryUsers"); }

	virtual void Initialize() override;
	virtual void ProcessResults() override;

	virtual void Finalize();
	virtual void TriggerDelegates();

protected:
	TArray<FUniqueNetIdRef> UsersToQuery;
	int32 LocalUserNum;
	FOnQueryUserInfoComplete Delegate;
	FOnlineError OnlineError;
	TUniqueNetIdMap<TSharedRef<FOnlineUserInfoGDK>> UserInfoMap;
	FGDKContextHandle GDKContext;
};
