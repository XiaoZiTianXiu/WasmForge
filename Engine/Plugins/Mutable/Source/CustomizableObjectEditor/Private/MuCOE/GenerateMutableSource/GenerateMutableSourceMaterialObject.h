// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeMaterialObject.h"
#include "MuT/NodeMaterialObjectParameter.h"

class UCONodeMaterialConstant;
class UCustomizableObjectNodeMaterialParameter;
class UEdGraphPin;
struct FMutableGraphGenerationContext;

namespace UE::Mutable::Private
{
	/** Converts the node owning a PC_Material_Object pin into a Mutable Material Object node. */
	Ptr<NodeMaterialObject> GenerateMutableSourceMaterialObject(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext);

	/** Generates or retrieves the Material Object parameter of a Material Parameter node. Also used by the node's PC_Material pin so both pins share the same runtime parameter. */
	Ptr<NodeMaterialObjectParameter> GenerateMutableSourceMaterialObjectParameter(const UCustomizableObjectNodeMaterialParameter& Node, FMutableGraphGenerationContext& GenerationContext);
}
