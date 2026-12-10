// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <cstdint>

namespace dna {

enum class MachineLearnedBehaviorOperationType : std::uint16_t {
    Unspecified,
    Gather,
    Scatter,
    MLP,
    WeightedSum
};

enum class MachineLearnedBehaviorParameterKey : std::uint16_t {
    JointTranslationType,
    JointRotationType,
    JointScaleType,
    JointCoordinateSystemAxisX,
    JointCoordinateSystemAxisY,
    JointCoordinateSystemAxisZ,
    JointRotationSignAxisX,
    JointRotationSignAxisY,
    JointRotationSignAxisZ,
    JointRotationSequence
};

}  // namespace dna
