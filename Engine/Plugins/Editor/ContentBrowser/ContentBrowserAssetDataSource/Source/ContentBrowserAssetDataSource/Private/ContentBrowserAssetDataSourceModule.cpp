// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"
#include "ContentBrowserAssetDataSource.h"
#include "ContentBrowserAssetDataSourceCommands.h"

class FContentBrowserAssetDataSourceModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		if (GIsEditor && !IsRunningCommandlet())
		{
			AssetDataSource.Reset(NewObject<UContentBrowserAssetDataSource>(GetTransientPackage(), "AssetData"));
			AssetDataSource->Initialize();
			
			FContentBrowserAssetDataSourceCommands::Register();
		}
	}

	virtual void ShutdownModule() override
	{
		if (GIsEditor && !IsRunningCommandlet())
		{
			AssetDataSource.Reset();
			FContentBrowserAssetDataSourceCommands::Unregister();
		}
	}

private:
	TStrongObjectPtr<UContentBrowserAssetDataSource> AssetDataSource;
};

IMPLEMENT_MODULE(FContentBrowserAssetDataSourceModule, ContentBrowserAssetDataSource);
