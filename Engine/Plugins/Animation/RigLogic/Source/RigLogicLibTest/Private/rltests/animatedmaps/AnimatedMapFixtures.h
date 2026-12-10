// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/animatedmaps/AnimatedMapsImpl.h"
#include "riglogic/conditionaltable/ConditionalTable.h"

#include <cstddef>

struct AnimatedMapsFactory {

    static rl4::AnimatedMapsImpl withDefaults(rl4::ConditionalTable&& conditionals, rl4::MemoryResource* memRes);
    static rl4::AnimatedMapsOutputInstance::Factory getInstanceFactory(std::uint16_t animatedMapCount);
};
