// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayStateTreeModule.h"
#include "Modules/ModuleManager.h"


//----------------------------------------------------------------------//
// IGameplayStateTreeModule
//----------------------------------------------------------------------//
IGameplayStateTreeModule& IGameplayStateTreeModule::Get()
{
	return FModuleManager::LoadModuleChecked<IGameplayStateTreeModule>("GameplayStateTreeModule");
}

bool IGameplayStateTreeModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded("GameplayStateTreeModule");
}


//----------------------------------------------------------------------//
// FGameplayStateTreeModule
//----------------------------------------------------------------------//
class FGameplayStateTreeModule : public IGameplayStateTreeModule
{
};

IMPLEMENT_MODULE(FGameplayStateTreeModule, GameplayStateTreeModule)
