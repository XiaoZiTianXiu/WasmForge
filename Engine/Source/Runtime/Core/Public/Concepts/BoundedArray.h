// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/Array.h"

namespace UE::Private::BoundedArray
{
	template <typename T>                 inline constexpr bool bIsBoundedArray       = false;
	template <typename T, unsigned int N> inline constexpr bool bIsBoundedArray<T[N]> = true;

	// This helper concept is used by both UE::CBoundedArray and UE::CUnboundedArray to ensure that the compiler
	// knows that bounded array and unbounded array types are mutually exclusive.
	template <typename T>
	concept CBoundedArrayImpl = bIsBoundedArray<T>;
}

namespace UE
{
	/**
	 * Concept which describes a bounded array type.
	 */
	template <typename T>
	concept CBoundedArray = UE::CArray<T> && UE::Private::BoundedArray::CBoundedArrayImpl<const volatile T>;
}
