// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogLiveLinkOpenTrackIO, Log, All);

/**
 * This module reads OpenTrackIO data from a UDP source.
 */
class FLiveLinkOpenTrackIOModule : public IModuleInterface
{
public:

	static FLiveLinkOpenTrackIOModule& Get()
	{
		return FModuleManager::Get().LoadModuleChecked<FLiveLinkOpenTrackIOModule>(TEXT("LiveLinkOpenTrackIO"));
	}

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
