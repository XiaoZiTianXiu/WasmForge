// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/blendshapes/BlendShapesOutputInstance.h"

namespace rl4 {

class BlendShapesNullOutputInstance : public BlendShapesOutputInstance {
public:
    ArrayView<float> getOutputBuffer() override;
    void resetOutputBuffer() override;
};

}  // namespace rl4
