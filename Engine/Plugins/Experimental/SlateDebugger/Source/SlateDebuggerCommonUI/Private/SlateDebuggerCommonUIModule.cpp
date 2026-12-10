// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIFocusContextProvider.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"

class FSlateDebuggerCommonUIModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		IModularFeatures::Get().RegisterModularFeature(ISlateDebuggerFocusContextProvider::GetModularFeatureName(), &FocusContextProvider);
	}

	virtual void ShutdownModule() override
	{
		IModularFeatures::Get().UnregisterModularFeature(ISlateDebuggerFocusContextProvider::GetModularFeatureName(), &FocusContextProvider);
	}

private:
	FCommonUIFocusContextProvider FocusContextProvider;
};

IMPLEMENT_MODULE(FSlateDebuggerCommonUIModule, SlateDebuggerCommonUI)
