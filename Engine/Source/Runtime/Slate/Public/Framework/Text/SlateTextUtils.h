// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "HAL/Platform.h"

enum class ETextOverflowPolicy : uint8;

namespace SlateTextUtils
{
	// Whether the given InOverflowPolicy is a valid Ellipsis policy
	SLATE_API bool IsEllipsisPolicy(const ETextOverflowPolicy& InOverflowPolicy);
}
