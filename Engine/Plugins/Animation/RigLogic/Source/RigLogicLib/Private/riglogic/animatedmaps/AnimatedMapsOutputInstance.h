// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"

#ifdef _MSC_VER
    #pragma warning(push)
    #pragma warning(disable : 4365 4987)
#endif
#include <functional>
#ifdef _MSC_VER
    #pragma warning(pop)
#endif

namespace rl4 {

class AnimatedMapsOutputInstance {
public:
    using Pointer = UniqueInstance<AnimatedMapsOutputInstance>::PointerType;
    using Factory = std::function<Pointer(MemoryResource*)>;

public:
    virtual ~AnimatedMapsOutputInstance();
    virtual ArrayView<float> getOutputBuffer() = 0;
    virtual void resetOutputBuffer() = 0;
};

}  // namespace rl4
