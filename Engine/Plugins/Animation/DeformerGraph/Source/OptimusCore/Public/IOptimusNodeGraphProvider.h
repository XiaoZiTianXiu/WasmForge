// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusNodeGraphProvider.generated.h"

class UOptimusNodeGraph;

UINTERFACE(MinimalAPI)
class UOptimusNodeGraphProvider :
	public UInterface
{
	GENERATED_BODY()
};

/**
* Interface that provides a mechanism to get a node graph to display
*/
class IOptimusNodeGraphProvider
{
	GENERATED_BODY()

public:
	virtual UOptimusNodeGraph* GetNodeGraphToShow() = 0;
};

