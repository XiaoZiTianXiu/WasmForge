// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/SameAs.h"

template <typename T>
class TSoftClassPtr;

namespace UE::Private::SoftClassPtr
{
	template <typename T>
	inline constexpr bool TIsTSoftClassPtr_V = false;

	template <typename T>
	inline constexpr bool TIsTSoftClassPtr_V<const volatile TSoftClassPtr<T>> = true;

	template <typename T>
	concept CTSoftClassPtrImpl = TIsTSoftClassPtr_V<T>;
}

namespace UE
{
	/**
	 * Concept which describes a TSoftClassPtr.
	 */
	template <typename T>
	concept CTSoftClassPtr = UE::Private::SoftClassPtr::CTSoftClassPtrImpl<const volatile T>;
}
