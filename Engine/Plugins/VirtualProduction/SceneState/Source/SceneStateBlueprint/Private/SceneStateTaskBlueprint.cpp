// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateTaskBlueprint.h"
#include "Tasks/SceneStateTaskGeneratedClass.h"

UClass* USceneStateTaskBlueprint::GetBlueprintClass() const
{
	return USceneStateTaskGeneratedClass::StaticClass();
}

void USceneStateTaskBlueprint::GetReparentingRules(TSet<const UClass*>& OutAllowedChildrenOfClasses, TSet<const UClass*>& OutDisallowedChildrenOfClasses) const
{
	OutAllowedChildrenOfClasses.Add(USceneStateTaskGeneratedClass::StaticClass());
}

bool USceneStateTaskBlueprint::SupportedByDefaultBlueprintFactory() const
{
	return false;
}
