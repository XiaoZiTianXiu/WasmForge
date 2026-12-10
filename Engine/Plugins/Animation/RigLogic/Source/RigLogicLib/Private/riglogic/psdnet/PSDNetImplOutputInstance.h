// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/psdnet/PSDNetOutputInstance.h"

#include <cstdint>

namespace rl4 {

class PSDNetImplOutputInstance : public PSDNetOutputInstance {
public:
    PSDNetImplOutputInstance(std::uint16_t controlCount, MemoryResource* memRes);
    void resetClampBuffer() override;
    ArrayView<float> getClampBuffer() override;

private:
    Vector<float> clampBuffer;
};

}  // namespace rl4
