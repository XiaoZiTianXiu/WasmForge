// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorModifierCoreBlueprint.h"

#include "Modifiers/Blueprints/ActorModifierCoreGeneratedClass.h"

#if WITH_EDITOR
UClass* UActorModifierCoreBlueprint::GetBlueprintClass() const
{
	return UActorModifierCoreGeneratedClass::StaticClass();
}

void UActorModifierCoreBlueprint::GetReparentingRules(TSet<const UClass*>& OutAllowedChildrenOfClasses, TSet<const UClass*>& OutDisallowedChildrenOfClasses) const
{
	OutAllowedChildrenOfClasses.Add(UActorModifierCoreGeneratedClass::StaticClass());
}

bool UActorModifierCoreBlueprint::SupportedByDefaultBlueprintFactory() const
{
	return false;
}
#endif
