// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ScriptMacros.h"
#include "UObject/UObjectGlobals.h"

#include "Interface.generated.h"

/**
 * Base class for all interfaces
 *
 */
UINTERFACE(MinimalAPI, meta=(IsBlueprintBase="true", CannotImplementInterfaceInBlueprint))
class UInterface : public UObject
{
	GENERATED_BODY()
public:
};

class IInterface
{
	GENERATED_BODY()
};
