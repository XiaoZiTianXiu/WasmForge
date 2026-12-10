// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManagerGDK.h"
#include "OnlineSubsystemGDKTypes.h"

class FOnlineSubsystemGDK;

/**
 * Async Task to send a session invite to friends
 */
class FOnlineAsyncTaskGDKSendSessionInviteToFriends
	: public FOnlineAsyncTaskGDK
{
public:
	FOnlineAsyncTaskGDKSendSessionInviteToFriends(FOnlineSubsystemGDK* InGDKSubsystem,
												   FGDKContextHandle InGDKContext,
												   FGDKMultiplayerSessionHandle InGDKSession,
												   const TArray<uint64>& InFriendsToInvite);
	virtual ~FOnlineAsyncTaskGDKSendSessionInviteToFriends() = default;

	//~ Begin FOnlineAsyncItem Interface
	virtual FString ToString() const override { return TEXT("FOnlineAsyncTaskGDKSendSessionInviteToFriends"); }

	virtual void Initialize() override;
	virtual void ProcessResults() override;

protected:
	FGDKMultiplayerSessionHandle GDKSession;
	TArray<uint64> FriendsToInvite;
	FGDKContextHandle GDKContext;
};
