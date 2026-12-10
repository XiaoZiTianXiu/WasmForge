// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace rl4 {

namespace ml {

namespace cpu {

template<typename TFVec, std::size_t Size>
struct HasSize {
    static constexpr bool value = (TFVec::size() == Size);
};

}  // namespace cpu

}  // namespace ml

}  // namespace rl4
