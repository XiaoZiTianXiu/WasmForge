// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusPropertyPinProvider.generated.h"


class UOptimusNodePin;


UINTERFACE(MinimalAPI)
class UOptimusPropertyPinProvider :
	public UInterface
{
	GENERATED_BODY()
};


class IOptimusPropertyPinProvider
{
	GENERATED_BODY()

public:
	virtual TArray<UOptimusNodePin*> GetPropertyPins() const = 0;
};
