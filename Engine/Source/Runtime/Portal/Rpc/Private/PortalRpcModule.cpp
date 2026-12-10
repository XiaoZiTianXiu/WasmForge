// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "IPortalRpcModule.h"
#include "PortalRpcLocator.h"
#include "PortalRpcResponder.h"
#include "PortalRpcServer.h"

class FPortalRpcModule
	: public IPortalRpcModule
{
public:

	// IModuleInterface interface
	virtual void StartupModule() override { }
	virtual void ShutdownModule() override { }

	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}

public:

	virtual TSharedRef<IPortalRpcLocator> CreateLocator() override
	{
		return FPortalRpcLocatorFactory::Create();
	}

	virtual TSharedRef<IPortalRpcResponder> CreateResponder() override
	{
		return FPortalRpcResponderFactory::Create();
	}

	virtual TSharedRef<IPortalRpcServer> CreateServer() override
	{
		return FPortalRpcServerFactory::Create();
	}

};

IMPLEMENT_MODULE(FPortalRpcModule, PortalRpc);
