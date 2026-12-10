// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/joints/JointsNullOutputInstance.h"

namespace rl4 {

ArrayView<float> JointsNullOutputInstance::getOutputBuffer() {
    return {};
}

void JointsNullOutputInstance::resetOutputBuffer() {
}

}  // namespace rl4
