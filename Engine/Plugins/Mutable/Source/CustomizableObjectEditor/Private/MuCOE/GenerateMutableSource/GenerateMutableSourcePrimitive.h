// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodePrimitive.h"

class UEdGraphPin;
struct FMutableGraphGenerationContext;

/** Convert the primitive subgraph hanging from Pin into a mutable source graph. */
UE::Mutable::Private::Ptr<UE::Mutable::Private::NodePrimitive> GenerateMutableSourcePrimitive(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext);
