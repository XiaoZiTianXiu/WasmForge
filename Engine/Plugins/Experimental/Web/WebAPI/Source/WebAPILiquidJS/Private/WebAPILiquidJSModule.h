// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWebAPILiquidJSModule.h"

#include "Templates/SharedPointer.h"

class FWebAPILiquidJSModule final
    : public IWebAPILiquidJSModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	bool TryStartWebApp() const;

private:
	/** The actual process that runs the middleman server. */
	TSharedPtr<class FWebAPILiquidJSProcess> WebApp;
};
