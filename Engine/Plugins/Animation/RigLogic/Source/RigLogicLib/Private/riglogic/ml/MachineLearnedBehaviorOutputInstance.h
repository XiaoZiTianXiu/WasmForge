// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"

namespace rl4 {

class MachineLearnedBehaviorOutputInstance {
public:
    using Pointer = UniqueInstance<MachineLearnedBehaviorOutputInstance>::PointerType;

public:
    virtual ~MachineLearnedBehaviorOutputInstance();
    virtual ArrayView<float> getMaskBuffer() = 0;
    virtual ConstArrayView<float> getMaskBuffer() const = 0;
    virtual std::uint16_t getMLOperationSetCount(std::uint16_t mlTypeIndex) const = 0;
    virtual std::uint16_t getMLOperationCount(std::uint16_t mlTypeIndex, std::uint16_t mlOperationSetIndex) const = 0;
};

}  // namespace rl4
