// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"

class URCBehaviourBlueprint;
class UBlueprint;
class UBlueprintGeneratedClass;

/** Helpers for "Blueprint Override" functionality - for creating custom BP Behaviours*/
namespace UE::RCLogicHelpers
{
	/** Launches the Create Blueprint dialog for creating custom Behaviour blueprints */
	UBlueprint* CreateBlueprintWithDialog(UClass* InBlueprintParentClass, const UPackage* InSourcePackage, TSubclassOf<UBlueprint> InBlueprintClassType, TSubclassOf<UBlueprintGeneratedClass> InBlueprintGeneratedCClassType);

	/** Opens the Blueprint Editor for a given custom Behaviour blueprint*/
	bool OpenBlueprintEditor(UBlueprint* InBlueprint);
}