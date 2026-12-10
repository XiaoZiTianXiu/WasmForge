// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "OptimusNodeLink.generated.h"

class UOptimusNodePin;

UCLASS(MinimalAPI)
class UOptimusNodeLink : public UObject
{
	GENERATED_BODY()

public:
	UOptimusNodeLink() = default;

	/** Returns the output pin on the node this link connects from. */
	UOptimusNodePin* GetNodeOutputPin() const { return NodeOutputPin; }

	/** Returns the input pin on the node that this link connects to. */
	UOptimusNodePin* GetNodeInputPin() const { return NodeInputPin; }

protected:
	friend class UOptimusNodeGraph;

	UPROPERTY()
	TObjectPtr<UOptimusNodePin> NodeOutputPin;

	UPROPERTY()
	TObjectPtr<UOptimusNodePin> NodeInputPin;
};
