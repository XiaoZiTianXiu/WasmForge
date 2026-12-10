// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/ml/MachineLearnedBehaviorOutputInstance.h"

namespace rl4 {

class MachineLearnedBehaviorNullOutputInstance : public MachineLearnedBehaviorOutputInstance {
public:
    ArrayView<float> getMaskBuffer() override;
    ConstArrayView<float> getMaskBuffer() const override;
    std::uint16_t getMLOperationSetCount(std::uint16_t /*unused*/) const override;
    std::uint16_t getMLOperationCount(std::uint16_t /*unused*/, std::uint16_t /*unused*/) const override;
};

}  // namespace rl4
