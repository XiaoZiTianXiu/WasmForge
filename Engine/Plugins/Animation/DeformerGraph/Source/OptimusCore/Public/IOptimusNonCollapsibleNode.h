// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusNonCollapsibleNode.generated.h"

UINTERFACE(MinimalAPI)
class UOptimusNonCollapsibleNode :
	public UInterface
{
	GENERATED_BODY()
};

/**
* Interface that provides a mechanism to prevent node from being included in a subgraph
*/
class IOptimusNonCollapsibleNode
{
	GENERATED_BODY()

};

