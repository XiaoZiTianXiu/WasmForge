// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Package/IPortalPackageInstaller.h"
#include "IMessageRpcClient.h"
#include "PortalPackageInstallerMessages.h"


class FPortalPackageInstallerProxy
	: public IPortalPackageInstaller
{
public:

	FPortalPackageInstallerProxy(const TSharedRef<IMessageRpcClient>& InRpc)
		: RpcClient(InRpc)
	{ }

	virtual ~FPortalPackageInstallerProxy() = default;

public:

	virtual TAsyncResult<bool> Install(const FString& Path, const FString& AppName, const FString& BuildLabel) override
	{
		return RpcClient->Call<FPortalPackageInstallerInstall>(Path, AppName, BuildLabel);
	}

	virtual TAsyncResult<bool> Uninstall(const FString& Path, const FString& AppName, const FString& BuildLabel, bool RemoveUserFiles) override
	{
		return RpcClient->Call<FPortalPackageInstallerUninstall>(Path, AppName, BuildLabel, RemoveUserFiles);
	}

private:

	TSharedRef<IMessageRpcClient> RpcClient;
};
