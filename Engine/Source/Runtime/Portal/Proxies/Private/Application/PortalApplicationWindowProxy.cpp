// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Application/PortalApplicationWindowProxy.h"
#include "Application/IPortalApplicationWindow.h"
#include "PortalApplicationWindowMessages.h"

class FPortalApplicationWindowProxy
	: public IPortalApplicationWindow
{
public:

	virtual ~FPortalApplicationWindowProxy() { }

	virtual bool IsAvailable() const override
	{
		return RpcClient->IsConnected();
	}

public:

	virtual TAsyncResult<bool> NavigateTo(const FString& Url) override
	{
		return RpcClient->Call<FPortalApplicationWindowNavigateTo>(Url);
	}

private:

	FPortalApplicationWindowProxy(const TSharedRef<IMessageRpcClient>& InRpcClient)
		: RpcClient(InRpcClient)
	{ }


private:

	TSharedRef<IMessageRpcClient> RpcClient;

	friend FPortalApplicationWindowProxyFactory;
};

TSharedRef<IPortalService> FPortalApplicationWindowProxyFactory::Create(const TSharedRef<IMessageRpcClient>& RpcClient)
{
	return MakeShareable(new FPortalApplicationWindowProxy(RpcClient));
}
