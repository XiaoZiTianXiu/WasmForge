// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeModifier.h"
#include "MuR/Ptr.h"
#include "Containers/Array.h"

class UEdGraphPin;
struct FMutableGraphGenerationContext;


namespace UE::Mutable::Private
{
	TArray<Ptr<NodeModifier>> GenerateMutableSourceModifier(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext);
}
