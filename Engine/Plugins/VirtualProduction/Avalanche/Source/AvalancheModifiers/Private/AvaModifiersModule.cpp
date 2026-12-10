// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaModifiersModule.h"

#include "AvaModifiersLog.h"
#include "AvaModifiersSceneTreeResolver.h"
#include "Engine/Level.h"
#include "Extensions/ActorModifierSceneTreeUpdateExtension.h"
#include "GameFramework/Actor.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogAvaModifier);

IMPLEMENT_MODULE(FAvalancheModifiersModule, AvalancheModifiers)

void FAvalancheModifiersModule::StartupModule()
{
	FActorModifierSceneTreeUpdateExtension::OnGetSceneTreeResolver().BindRaw(this, &FAvalancheModifiersModule::GetSceneTreeResolver);
}

void FAvalancheModifiersModule::ShutdownModule()
{
	FActorModifierSceneTreeUpdateExtension::OnGetSceneTreeResolver().Unbind();
}

TSharedPtr<IActorModifierSceneTreeCustomResolver> FAvalancheModifiersModule::GetSceneTreeResolver(ULevel* InLevel)
{
	if (IsValid(InLevel))
	{
		return MakeShared<FAvaModifiersSceneTreeResolver>(InLevel);
	}

	return nullptr;
}
