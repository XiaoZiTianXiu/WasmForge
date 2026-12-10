// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/joints/cpu/quaternions/QuaternionJointsBuilderFactory.h"

#include "riglogic/joints/cpu/quaternions/QuaternionJointsBuilder.h"

namespace rl4 {

UniqueInstance<JointsBuilder>::PointerType QuaternionJointsBuilderFactory::create(const Configuration& config,
                                                                                  RigMetadata* meta,
                                                                                  MemoryResource* memRes) {
    return UniqueInstance<QuaternionJointsBuilder, JointsBuilder>::with(memRes).create(config, meta, memRes);
}

}  // namespace rl4
