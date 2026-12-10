// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/ml/MachineLearnedBehaviorNullOutputInstance.h"

namespace rl4 {

ArrayView<float> MachineLearnedBehaviorNullOutputInstance::getMaskBuffer() {
    return {};
}

ConstArrayView<float> MachineLearnedBehaviorNullOutputInstance::getMaskBuffer() const {
    return {};
}

std::uint16_t MachineLearnedBehaviorNullOutputInstance::getMLOperationSetCount(std::uint16_t /*unused*/) const {
    return {};
}

std::uint16_t MachineLearnedBehaviorNullOutputInstance::getMLOperationCount(std::uint16_t /*unused*/,
                                                                            std::uint16_t /*unused*/) const {
    return {};
}

}  // namespace rl4
