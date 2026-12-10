// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "GlobalConfigurationRouter.h"

/**
 * Data router that uses console commands to register data with the system:
 * GCD.RegisterValue Name "Value"
 * GCD.UnregisterValue Name
 */
class FGlobalConfigurationConsoleCommandRouter : public IGlobalConfigurationRouter
{
public:
	FGlobalConfigurationConsoleCommandRouter();

	virtual TSharedPtr<FJsonValue> TryGetDataFromRouter(const FString& EntryName) const override;
	virtual void GetAllDataFromRouter(TMap<FString, TSharedRef<FJsonValue>>& DataOut) const override;
};
