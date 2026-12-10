// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/SameAs.h"

struct FWeakObjectPtr;

template <typename T, typename Base>
struct TWeakObjectPtr;

namespace UE::Private::WeakObjectPtr
{
	template <typename QualifiedType>
	inline constexpr bool TIsTWeakObjectPtr_V = false;

	template <typename T, typename Base>
	inline constexpr bool TIsTWeakObjectPtr_V<const volatile TWeakObjectPtr<T, Base>> = true;

	template <typename QualifiedType>
	concept CTWeakObjectPtrImpl = UE::CSameAs<QualifiedType, const volatile FWeakObjectPtr> || TIsTWeakObjectPtr_V<QualifiedType>;
}

namespace UE
{
	/**
	 * Concept which describes FWeakObjectPtr or TWeakObjectPtr.
	 */
	template <typename T>
	concept CTWeakObjectPtr = UE::Private::WeakObjectPtr::CTWeakObjectPtrImpl<const volatile T>;
}
