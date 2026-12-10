// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

#include "Concepts/Array.h"
#include "Concepts/BoundedArray.h"

namespace UE
{
	/**
	 * Concept which describes an unbounded array type.
	 */
	template <typename T>
	concept CUnboundedArray = UE::CArray<T> && !UE::Private::BoundedArray::CBoundedArrayImpl<const volatile T>;
}
