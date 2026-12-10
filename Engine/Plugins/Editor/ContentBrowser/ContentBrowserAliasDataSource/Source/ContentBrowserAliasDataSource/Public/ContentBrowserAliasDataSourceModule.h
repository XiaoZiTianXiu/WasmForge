// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ContentBrowserAliasDataSource.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class FContentBrowserAliasDataSourceModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override;
	virtual void PreUnloadCallback() override;

	UE_DEPRECATED(5.4, "Call TryGetAliasDataSource instead.")
	TWeakObjectPtr<UContentBrowserAliasDataSource> GetAliasDataSource() { return AliasDataSource.Get(); }

	CONTENTBROWSERALIASDATASOURCE_API UContentBrowserAliasDataSource* TryGetAliasDataSource();

private:
	TStrongObjectPtr<UContentBrowserAliasDataSource> AliasDataSource;
};
