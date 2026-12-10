// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/riglogic/Configuration.h"

namespace rl4 {

template<class Archive>
void serialize(Archive& archive, Configuration& config) {
    archive(config.calculationType,
            config.loadJoints,
            config.loadBlendShapes,
            config.loadAnimatedMaps,
            config.loadMachineLearnedBehavior,
            config.loadRBFBehavior,
            config.loadTwistSwingBehavior,
            config.translationType,
            config.rotationType,
            config.scaleType,
            config.translationPruningThreshold,
            config.rotationPruningThreshold,
            config.scalePruningThreshold);
}

}  // namespace rl4
