// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/joints/JointsBuilder.h"
#include "riglogic/riglogic/Configuration.h"

namespace rl4 {

struct TwistSwingJointsBuilderFactory {
    static UniqueInstance<JointsBuilder>::PointerType create(const Configuration& config,
                                                             RigMetadata* meta,
                                                             MemoryResource* memRes);
};

}  // namespace rl4
