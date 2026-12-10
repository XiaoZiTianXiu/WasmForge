// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/blendshapes/BlendShapesNullOutputInstance.h"

#include <cstdint>

namespace rl4 {

ArrayView<float> BlendShapesNullOutputInstance::getOutputBuffer() {
    return {};
}

void BlendShapesNullOutputInstance::resetOutputBuffer() {
}

}  // namespace rl4
