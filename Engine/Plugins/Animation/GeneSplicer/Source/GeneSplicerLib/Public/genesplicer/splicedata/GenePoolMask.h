// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "genesplicer/Defs.h"

#include <cstdint>

namespace gs4 {

enum class GenePoolMask : std::uint32_t {
    NeutralMeshes = 1,
    BlendShapes = 2,
    SkinWeights = 4,
    NeutralJoints = 8,
    JointBehavior = 16,
    All = 31
};

GSAPI GenePoolMask operator~(GenePoolMask a);
GSAPI GenePoolMask operator|(GenePoolMask a, GenePoolMask b);
GSAPI GenePoolMask operator&(GenePoolMask a, GenePoolMask b);

}  // namespace gs4
