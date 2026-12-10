// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnalyticsLog.h"
#include "AnalyticsProviderLog.h"

IMPLEMENT_MODULE( FAnalyticsLog, AnalyticsLog );

void FAnalyticsLog::StartupModule()
{
}

void FAnalyticsLog::ShutdownModule()
{
}

TSharedPtr<IAnalyticsProvider> FAnalyticsLog::CreateAnalyticsProvider(const FAnalyticsProviderConfigurationDelegate& GetConfigValue) const
{
	if (GetConfigValue.IsBound())
	{
		return MakeShared<FAnalyticsProviderLog>(GetConfigValue);
	}

	return nullptr;
}

