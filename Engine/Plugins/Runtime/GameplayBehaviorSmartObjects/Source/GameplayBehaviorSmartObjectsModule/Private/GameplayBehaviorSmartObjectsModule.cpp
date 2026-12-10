// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayBehaviorSmartObjectsModule.h"
#include "Modules/ModuleManager.h"


//----------------------------------------------------------------------//
// IGameplayBehaviorSmartObjectsModule
//----------------------------------------------------------------------//
IGameplayBehaviorSmartObjectsModule& IGameplayBehaviorSmartObjectsModule::Get()
{
	return FModuleManager::LoadModuleChecked<IGameplayBehaviorSmartObjectsModule>("GameplayBehaviorSmartObjectsModule");
}

bool IGameplayBehaviorSmartObjectsModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded("GameplayBehaviorSmartObjectsModule");
}


//----------------------------------------------------------------------//
// FGameplayBehaviorSmartObjectsModule
//----------------------------------------------------------------------//
class FGameplayBehaviorSmartObjectsModule : public IGameplayBehaviorSmartObjectsModule
{
};

IMPLEMENT_MODULE(FGameplayBehaviorSmartObjectsModule, GameplayBehaviorSmartObjectsModule)
