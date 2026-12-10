// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/animatedmaps/AnimatedMapsNullOutputInstance.h"

#include "riglogic/TypeDefs.h"

namespace rl4 {

ArrayView<float> AnimatedMapsNullOutputInstance::getOutputBuffer() {
    return {};
}

void AnimatedMapsNullOutputInstance::resetOutputBuffer() {
}

}  // namespace rl4
