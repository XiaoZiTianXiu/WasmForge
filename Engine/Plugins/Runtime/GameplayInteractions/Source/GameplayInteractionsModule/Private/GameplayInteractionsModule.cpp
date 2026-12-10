// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayInteractionsModule.h"
#include "Modules/ModuleManager.h"


//----------------------------------------------------------------------//
// IGameplayInteractionsModule
//----------------------------------------------------------------------//
IGameplayInteractionsModule& IGameplayInteractionsModule::Get()
{
	return FModuleManager::LoadModuleChecked<IGameplayInteractionsModule>("GameplayInteractionsModule");
}

bool IGameplayInteractionsModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded("GameplayInteractionsModule");
}


//----------------------------------------------------------------------//
// FGameplayInteractionsModule
//----------------------------------------------------------------------//
class FGameplayInteractionsModule : public IGameplayInteractionsModule
{
};

IMPLEMENT_MODULE(FGameplayInteractionsModule, GameplayInteractionsModule)
