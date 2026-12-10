// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Account/PortalUserLoginProxy.h"
#include "Account/IPortalUserLogin.h"
#include "PortalUserLoginMessages.h"

class FPortalUserLoginProxy
	: public IPortalUserLogin
{
public:

	virtual ~FPortalUserLoginProxy() { }

	virtual bool IsAvailable() const override
	{
		return RpcClient->IsConnected();
	}

public:

	virtual TAsyncResult<bool> PromptUserForSignIn() override
	{
		return RpcClient->Call<FPortalUserLoginPromptUserForSignIn>();
	}


private:

	FPortalUserLoginProxy(const TSharedRef<IMessageRpcClient>& InRpcClient)
		: RpcClient(InRpcClient)
	{ }


private:

	TSharedRef<IMessageRpcClient> RpcClient;

	friend FPortalUserLoginProxyFactory;
};

TSharedRef<IPortalService> FPortalUserLoginProxyFactory::Create(const TSharedRef<IMessageRpcClient>& RpcClient)
{
	return MakeShareable(new FPortalUserLoginProxy(RpcClient));
}
