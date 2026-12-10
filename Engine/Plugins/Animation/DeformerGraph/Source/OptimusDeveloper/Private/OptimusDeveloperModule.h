// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IOptimusDeveloperModule.h"

class FOptimusDeveloperModule : public IOptimusDeveloperModule
{
public:
	/** IModuleInterface implementation */
	void StartupModule() override;
	void ShutdownModule() override;
};

DECLARE_LOG_CATEGORY_EXTERN(LogOptimusDeveloper, Log, All);
