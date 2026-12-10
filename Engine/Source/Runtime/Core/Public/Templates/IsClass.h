// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/**
 * Determines if T is a struct/class type
 */
template <typename T>
struct TIsClass
{
private:
	template <typename U> static uint16 Func(int U::*);
	template <typename U> static uint8  Func(...);

public:
	enum { Value = !__is_union(T) && sizeof(Func<T>(0)) - 1 };
};
