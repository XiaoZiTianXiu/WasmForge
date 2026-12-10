// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITakeRecorderNamingTokensModule.h"
#include "TakeRecorderNamingTokensLog.h"

class FTakeRecorderNamingTokensModule : public ITakeRecorderNamingTokensModule
{
	virtual void StartupModule() override
	{
	}

	virtual void ShutdownModule() override
	{
	}
};

IMPLEMENT_MODULE(FTakeRecorderNamingTokensModule, TakeRecorderNamingTokens);
DEFINE_LOG_CATEGORY(LogTakeRecorderNamingTokens);