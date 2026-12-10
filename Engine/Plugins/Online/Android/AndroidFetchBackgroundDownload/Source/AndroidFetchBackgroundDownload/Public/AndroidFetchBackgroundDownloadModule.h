// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#include "AndroidPlatformBackgroundHttpModularFeatureWrapper.h"

DECLARE_LOG_CATEGORY_EXTERN(LogAndroidBackgroundService, Log, All);

/**
 * The public interface to this module.  In most cases, this interface is only public to sibling modules 
 * within this plugin.
 */
class FAndroidFetchBackgroundDownloadModule : public IModuleInterface
{
public:
    /** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedPtr<FAndroidPlatformBackgroundHttpModularFeatureWrapper, ESPMode::ThreadSafe> FeatureWrapper;
};

