// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldConditionsModule.h"

#define LOCTEXT_NAMESPACE "WorldConditions"

class FWorldConditionsModule : public IWorldConditionsModule
{
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE(FWorldConditionsModule, WorldConditions)

void FWorldConditionsModule::StartupModule()
{
}

void FWorldConditionsModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
