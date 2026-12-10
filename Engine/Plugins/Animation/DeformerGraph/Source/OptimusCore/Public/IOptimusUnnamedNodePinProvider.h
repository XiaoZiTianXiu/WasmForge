// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusUnnamedNodePinProvider.generated.h"

class UOptimusNodePin;

UINTERFACE(MinimalAPI)
class UOptimusUnnamedNodePinProvider :
	public UInterface
{
	GENERATED_BODY()
};

/**
* Interface that provides a mechanism to add pins to node from existing pins
*/
class IOptimusUnnamedNodePinProvider
{
	GENERATED_BODY()

public:
	virtual bool IsPinNameHidden(UOptimusNodePin* InPin) const = 0;
	virtual FName GetNameForAdderPin(UOptimusNodePin* InPin) const = 0;
};
