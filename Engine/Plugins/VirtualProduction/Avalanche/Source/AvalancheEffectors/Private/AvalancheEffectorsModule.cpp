// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvalancheEffectorsModule.h"

#include "AvalancheEffectorsSceneTreeResolver.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/CEClonerSubsystem.h"
#include "Templates/SharedPointer.h"

void FAvalancheEffectorsModule::StartupModule()
{
	UCEClonerSubsystem::OnGetSceneTreeResolver().BindStatic(&FAvalancheEffectorsModule::CreateSceneTreeResolver);
}

void FAvalancheEffectorsModule::ShutdownModule()
{
	UCEClonerSubsystem::OnGetSceneTreeResolver().Unbind();
}

TSharedPtr<ICEClonerSceneTreeCustomResolver> FAvalancheEffectorsModule::CreateSceneTreeResolver(ULevel* InLevel)
{
	if (IsValid(InLevel))
	{
		return MakeShared<FAvaEffectorsSceneTreeResolver>(InLevel);
	}

	return nullptr;
}

IMPLEMENT_MODULE(FAvalancheEffectorsModule, AvalancheEffectors)
