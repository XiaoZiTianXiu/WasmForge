// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusNodePairProvider.generated.h"

UINTERFACE(MinimalAPI)
class UOptimusNodePairProvider :
	public UInterface
{
	GENERATED_BODY()
};

/**
* Interface that provides a mechanism to add pins to node from existing pins
*/
class IOptimusNodePairProvider
{
	GENERATED_BODY()

public:

	virtual void PairToCounterpartNode(const IOptimusNodePairProvider* NodePairProvider) = 0;
};

