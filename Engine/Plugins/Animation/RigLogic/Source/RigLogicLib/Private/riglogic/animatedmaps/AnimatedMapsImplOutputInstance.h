// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/animatedmaps/AnimatedMapsOutputInstance.h"

#include <cstdint>

namespace rl4 {

class AnimatedMapsImplOutputInstance : public AnimatedMapsOutputInstance {
public:
    AnimatedMapsImplOutputInstance(std::uint16_t animatedMapCount, MemoryResource* memRes);
    ArrayView<float> getOutputBuffer() override;
    void resetOutputBuffer() override;

private:
    Vector<float> outputBuffer;
};

}  // namespace rl4
