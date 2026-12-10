// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#if WITH_GRDK

#include "CoreMinimal.h"
#include "Online/SocialCommon.h"

namespace UE::Online {

class FOnlineServicesXbl;

class FSocialXbl : public FSocialCommon
{
public:

	FSocialXbl(FOnlineServicesXbl& InServices);

	// TOnlineComponent
	virtual void Initialize() override;
	virtual void PreShutdown() override;
	virtual void Tick(float DeltaSeconds) override;

	// Begin ISocial
	virtual TOnlineAsyncOpHandle<FQueryFriends> QueryFriends(FQueryFriends::Params&& Params) override;
	virtual TOnlineResult<FGetFriends> GetFriends(FGetFriends::Params&& Params) override;
	virtual TOnlineAsyncOpHandle<FSendFriendInvite> SendFriendInvite(FSendFriendInvite::Params&& Params) override;
	virtual TOnlineAsyncOpHandle<FQueryBlockedUsers> QueryBlockedUsers(FQueryBlockedUsers::Params&& Params) override;
	virtual TOnlineResult<FGetBlockedUsers> GetBlockedUsers(FGetBlockedUsers::Params&& Params) override;
	// End ISocial

private:

	FOnlineServicesXbl& Services;
	TMap<FAccountId, TMap<FAccountId, TSharedRef<FFriend>>> FriendsLists;
	TMap<FAccountId, TArray<FAccountId>> AvoidLists;

};

} // namespace UE::Online
#endif // WITH_GRDK
