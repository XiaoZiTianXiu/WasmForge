// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavAreas/NavArea.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "NavArea_Null.generated.h"

class UObject;

/** In general represents an empty area, that cannot be traversed by anyone. Ever.*/
UCLASS(Config=Engine, MinimalAPI)
class UNavArea_Null : public UNavArea
{
	GENERATED_UCLASS_BODY()
};
