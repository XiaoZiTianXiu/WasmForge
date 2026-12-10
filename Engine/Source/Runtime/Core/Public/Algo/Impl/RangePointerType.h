// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h" // For DeclVal

namespace AlgoImpl
{
	/**
	 * Traits class whose Type member is the pointer type to an element of the range.
	 */
	template <typename RangeType>
	struct TRangePointerType
	{
		using Type = decltype(&*DeclVal<RangeType&>().begin());
	};

	template <typename T, unsigned int N>
	struct TRangePointerType<T[N]>
	{
		using Type = T*;
	};
}
