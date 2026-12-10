// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/StaticAssertCompleteType.h"

/**
 * Traits class which tests if a type is a UEnum class.
 */
template <typename T>
struct TIsUEnumClass
{
	UE_STATIC_ASSERT_COMPLETE_TYPE(T, "TIsUEnumClass instantiated with an incomplete type");
	enum { Value = false };
};
