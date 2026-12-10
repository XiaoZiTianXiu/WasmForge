// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GASToolsets.h"

#include "AbilitySystemInspectorToolset.h"
#include "AttributeSetToolset.h"
#include "Editor.h"
#include "GameplayAbilityToolset.h"
#include "GameplayCueToolset.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

/*virtual*/ void FGASToolsetsModule::StartupModule()
{
	UToolsetRegistry::RegisterToolsetClass(UGameplayAbilityToolset::StaticClass());
	UToolsetRegistry::RegisterToolsetClass(UGameplayCueToolset::StaticClass());
	UToolsetRegistry::RegisterToolsetClass(UAttributeSetToolset::StaticClass());
	UToolsetRegistry::RegisterToolsetClass(UAbilitySystemInspectorToolset::StaticClass());
}

/*virtual*/ void FGASToolsetsModule::ShutdownModule()
{
	if (UObjectInitialized())
	{
		UToolsetRegistry::UnregisterToolsetClass(UAbilitySystemInspectorToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UAttributeSetToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UGameplayCueToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UGameplayAbilityToolset::StaticClass());
	}
}

IMPLEMENT_MODULE(FGASToolsetsModule, GASToolsets);
DEFINE_LOG_CATEGORY(LogGASToolsets);
