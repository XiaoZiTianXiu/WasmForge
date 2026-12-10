// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "GameFramework/Actor.h"
#include "LandscapeBlueprintBrushBase.h"

#include "LandscapeBlueprintBrush.generated.h"

UCLASS(MinimalAPI, Abstract, Blueprintable, hidecategories = (Replication, Input, LOD, Actor, Rendering), showcategories = (Cooking))
class ALandscapeBlueprintBrush : public ALandscapeBlueprintBrushBase
{
	GENERATED_UCLASS_BODY()
};
