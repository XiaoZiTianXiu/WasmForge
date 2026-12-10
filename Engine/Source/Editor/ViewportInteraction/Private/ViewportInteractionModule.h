// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IViewportInteractionModule.h"

class FViewportInteractionModule
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	: public IViewportInteractionModule
PRAGMA_ENABLE_DEPRECATION_WARNINGS
{
public:
	
	FViewportInteractionModule();
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual ~FViewportInteractionModule();
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	// FModuleInterface overrides
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	virtual void PostLoadCallback() override;
	virtual bool SupportsDynamicReloading() override
	{
		return true;
	}
	
	static void ToggleMode();

	void EnabledViewportWorldInteractionFromCommand(const bool bEnabled);
	bool EnabledViewportWorldInteractionFromCommand();

private:

	/** If we started the ViewportWorldInteraction from Toggle command. */
	bool bEnabledViewportWorldInteractionFromCommand;
};
