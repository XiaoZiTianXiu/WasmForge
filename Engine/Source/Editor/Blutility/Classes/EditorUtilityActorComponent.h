// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * Base class of any editor-only actor components
 */

#pragma once

#include "Components/ActorComponent.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "EditorUtilityActorComponent.generated.h"

class UObject;


UCLASS(MinimalAPI, Abstract, Blueprintable, meta = (ShowWorldContextPin))
class UEditorUtilityActorComponent : public UActorComponent
{
	GENERATED_UCLASS_BODY()

	
};
