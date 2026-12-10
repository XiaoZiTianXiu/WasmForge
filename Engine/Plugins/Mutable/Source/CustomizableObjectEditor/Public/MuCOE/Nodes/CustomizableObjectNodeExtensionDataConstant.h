// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CustomizableObjectNodeExtensionDataConstant.generated.h"

/**
 * A base class for nodes that output a constant FExtensionData.
 *
 * This is typically used to import an Unreal asset into the Customizable Object graph.
 */
UCLASS(MinimalAPI, abstract)
class UCustomizableObjectNodeExtensionDataConstant : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:
	virtual bool IsAffectedByLOD() const override { return false; }
};

