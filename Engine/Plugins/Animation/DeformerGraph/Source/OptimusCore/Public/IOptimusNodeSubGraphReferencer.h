// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusNodeSubGraphReferencer.generated.h"

class UOptimusNodeGraph;
class UOptimusNodeSubGraph;
class UOptimusComponentSourceBinding;
class UOptimusNodePin;
struct FOptimusPinTraversalContext;

UINTERFACE(MinimalAPI)
class UOptimusNodeSubGraphReferencer :
	public UInterface
{
	GENERATED_BODY()
};

/**
* Interface that provides a mechanism to get a node graph to display
*/
class IOptimusNodeSubGraphReferencer
{
	GENERATED_BODY()

public:
	virtual UOptimusNodeSubGraph* GetReferencedSubGraph() const = 0;
	virtual UOptimusComponentSourceBinding* GetDefaultComponentBinding(const FOptimusPinTraversalContext& InTraversalContext) const = 0;
	virtual UOptimusNodePin* GetDefaultComponentBindingPin() const = 0;
};

