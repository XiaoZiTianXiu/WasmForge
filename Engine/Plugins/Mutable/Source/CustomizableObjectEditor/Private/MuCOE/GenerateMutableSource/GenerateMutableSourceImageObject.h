// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeImageObject.h"

class UEdGraphPin;
struct FMutableGraphGenerationContext;


namespace UE::Mutable::Private
{
	/** Converts a Texture Object pin into a Mutable Image Object node. Null, with a logged message, for nodes not supported yet. */
	Ptr<NodeImageObject> GenerateMutableSourceImageObject(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext);
}
