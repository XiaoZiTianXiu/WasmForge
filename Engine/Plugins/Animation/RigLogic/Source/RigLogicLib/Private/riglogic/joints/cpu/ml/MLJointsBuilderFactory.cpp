// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/joints/cpu/ml/MLJointsBuilderFactory.h"

#include "riglogic/joints/cpu/ml/MLJointsBuilder.h"
#include "riglogic/system/simd/Detect.h"

namespace rl4 {

UniqueInstance<JointsBuilder>::PointerType MLJointsBuilderFactory::create(const Configuration& config,
                                                                          RigMetadata* meta,
                                                                          MemoryResource* memRes) {
    return UniqueInstance<ml::MLJointsBuilder, JointsBuilder>::with(memRes).create(config, meta, memRes);
}

}  // namespace rl4
