// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "USDTestsModule.h"

#include "USDMemory.h"

class FUsdTestsModule : public IUsdTestsModule
{
public:
	virtual void StartupModule() override
	{
		LLM_SCOPE_BYTAG(Usd);
	}

	virtual void ShutdownModule() override
	{
	}
};

IMPLEMENT_MODULE_USD(FUsdTestsModule, USDTests);
