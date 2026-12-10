// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::Mass::Private
{
	// Index 0 is a sentinel for an Empty/Unset EntityHandle
	constexpr int32 InvalidEntityIndex = 0;
} // namespace UE::Mass::Private