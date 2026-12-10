// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/joints/cpu/quaternions/RotationAdapters.h"
#include "riglogic/riglogic/Configuration.h"

#include <cstddef>

template<class TRotationAdapter>
struct RotationOutputTypeSelector;

template<>
struct RotationOutputTypeSelector<rl4::PassthroughAdapter> {
    static constexpr std::size_t value() {
        return 0ul;
    }

    static constexpr rl4::RotationType rotation() {
        return rl4::RotationType::Quaternions;
    }
};

template<typename T>
struct RotationOutputTypeSelector<rl4::QuaternionsToEulerAngles<T, tdm::rot_seq::zyx>> {
    static constexpr std::size_t value() {
        return 1ul;
    }

    static constexpr rl4::RotationType rotation() {
        return rl4::RotationType::EulerAngles;
    }
};
