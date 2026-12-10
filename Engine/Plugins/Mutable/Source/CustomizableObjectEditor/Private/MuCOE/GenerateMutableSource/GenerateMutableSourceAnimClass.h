// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeAnimClass.h"

class UEdGraphPin;
struct FMutableGraphGenerationContext;

/** Convert a CustomizableObject Source Graph Anim Class pin into a mutable source graph node. */
UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClass> GenerateMutableSourceAnimClass(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext);
