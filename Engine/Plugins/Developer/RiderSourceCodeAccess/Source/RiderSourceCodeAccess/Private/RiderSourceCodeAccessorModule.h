// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISourceCodeAccessModule.h"

class FRiderSourceCodeAccessModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	virtual bool SupportsDynamicReloading() override;
private:
	void GenerateSlnAccessors(const TArray<struct FInstallInfo>& InstallInfos);
	void GenerateUprojectAccessors(const TArray<struct FInstallInfo>& InstallInfos);
	TMultiMap<FName, TSharedRef<ISourceCodeAccessor>> RiderSourceCodeAccessors;
};
