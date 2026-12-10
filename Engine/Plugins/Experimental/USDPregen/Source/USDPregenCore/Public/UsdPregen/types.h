// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UsdPregen/pregen.h"

#include <cstdint>

PREGEN_NAMESPACE_OPEN_SCOPE

namespace types {

typedef std::int32_t int32;
inline constexpr int32 InvalidIndex = -1;

} // namespace types

PREGEN_NAMESPACE_CLOSE_SCOPE
