// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnalyticsCSV.h"
#include "AnalyticsProviderCSV.h"

IMPLEMENT_MODULE( FAnalyticsCSV, AnalyticsCSV );

void FAnalyticsCSV::StartupModule()
{
}

void FAnalyticsCSV::ShutdownModule()
{
}

TSharedPtr<IAnalyticsProvider> FAnalyticsCSV::CreateAnalyticsProvider(const FAnalyticsProviderConfigurationDelegate& GetConfigValue) const
{
	if (GetConfigValue.IsBound())
	{
		return MakeShared<FAnalyticsProviderCSV>(GetConfigValue);
	}

	return nullptr;
}

