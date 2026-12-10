// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/joints/JointsBuilder.h"

#include "riglogic/TypeDefs.h"
#include "riglogic/joints/cpu/CPUJointsBuilder.h"

namespace rl4 {

JointsBuilder::~JointsBuilder() = default;

JointsBuilder::Pointer JointsBuilder::create(const Configuration& config, RigMetadata* meta, MemoryResource* memRes) {
    return UniqueInstance<CPUJointsBuilder, JointsBuilder>::with(memRes).create(config, meta, memRes);
}

}  // namespace rl4
