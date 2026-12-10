// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusPinMutabilityDefiner.generated.h"


class UOptimusNodePin;
UINTERFACE(MinimalAPI)
class UOptimusPinMutabilityDefiner :
	public UInterface
{
	GENERATED_BODY()
};

UENUM()
enum class EOptimusPinMutability
{
	Undefined,
	Immutable,
	Mutable,
};

class IOptimusPinMutabilityDefiner
{
	GENERATED_BODY()

public:
	// Returns whether the output pin is mutable, immutable or undefined
	virtual EOptimusPinMutability GetOutputPinMutability(const UOptimusNodePin* InPin) const = 0;
};
