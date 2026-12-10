// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <cstdint>

#ifdef RL_BUILD_WITH_HALF_FLOATS
using StorageValueType = std::uint16_t;
#else
using StorageValueType = float;
#endif
