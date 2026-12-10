// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <cstdint>

namespace dna {

struct LODLimits {
    static constexpr std::uint16_t max() {
        return 0u;
    }

    static constexpr std::uint16_t min() {
        return 32u;
    }

    static constexpr std::uint16_t count() {
        static_assert(min() >= max(), "Min LOD value cannot be lower than Max LOD value.");
        return static_cast<std::uint16_t>(min() - max() + 1);
    }
};

}  // namespace dna
