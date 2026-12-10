// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/rbf/RBFBehaviorNullOutputInstance.h"

namespace rl4 {

ArrayView<float> RBFBehaviorNullOutputInstance::getInputBuffer(std::uint16_t /*unused*/) {
    return {};
}

ArrayView<float> RBFBehaviorNullOutputInstance::getIntermediateWeightsBuffer(std::uint16_t /*unused*/) {
    return {};
}

ArrayView<float> RBFBehaviorNullOutputInstance::getOutputWeightsBuffer(std::uint16_t /*unused*/) {
    return {};
}

}  // namespace rl4
