// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/OptimusNode_ResourceAccessorBase.h"

#include "OptimusNode_GetResource.generated.h"


class UOptimusResourceDescription;


UCLASS(Hidden)
class UOptimusNode_GetResource
	: public UOptimusNode_ResourceAccessorBase
{
	GENERATED_BODY()

	// IOptimusDataInterfaceProvider implementations
	int32 GetDataFunctionIndexFromPin(const UOptimusNodePin* InPin) const override;

protected:
	void ConstructNode() override;
};
