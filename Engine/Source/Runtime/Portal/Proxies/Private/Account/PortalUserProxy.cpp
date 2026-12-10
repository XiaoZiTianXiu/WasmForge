// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Account/PortalUserProxy.h"
#include "Account/IPortalUser.h"
#include "PortalUserMessages.h"

class FPortalUserProxy
	: public IPortalUser
{
public:

	virtual ~FPortalUserProxy() { }

	virtual bool IsAvailable() const override
	{
		return RpcClient->IsConnected();
	}

public:

	virtual TAsyncResult<FPortalUserDetails> GetUserDetails() override
	{
		return RpcClient->Call<FPortalUserGetUserDetails>();
	}
	
	virtual TAsyncResult<FPortalUserIsEntitledToItemResult> IsEntitledToItem(const FString& ItemId, EEntitlementCacheLevelRequest CacheLevel) override
	{
		return RpcClient->Call<FPortalUserIsEntitledToItem>(ItemId, CacheLevel);
	}

private:

	FPortalUserProxy(const TSharedRef<IMessageRpcClient>& InRpcClient)
		: RpcClient(InRpcClient)
	{ }

private:

	TSharedRef<IMessageRpcClient> RpcClient;

	friend FPortalUserProxyFactory;
};

TSharedRef<IPortalService> FPortalUserProxyFactory::Create(const TSharedRef<IMessageRpcClient>& RpcClient)
{
	return MakeShareable(new FPortalUserProxy(RpcClient));
}
