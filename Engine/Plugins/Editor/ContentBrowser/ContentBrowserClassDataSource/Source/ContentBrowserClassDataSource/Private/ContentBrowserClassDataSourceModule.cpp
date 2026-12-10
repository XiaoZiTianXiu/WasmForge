// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"
#include "ContentBrowserClassDataSource.h"

class FContentBrowserClassDataSourceModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		ClassDataSource.Reset(NewObject<UContentBrowserClassDataSource>(GetTransientPackage(), "ClassData"));
		ClassDataSource->Initialize();
	}

	virtual void ShutdownModule() override
	{
		ClassDataSource.Reset();
	}

private:
	TStrongObjectPtr<UContentBrowserClassDataSource> ClassDataSource;
};

IMPLEMENT_MODULE(FContentBrowserClassDataSourceModule, ContentBrowserClassDataSource);
