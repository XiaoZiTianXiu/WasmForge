// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/CompleteType.h"
#include "Concepts/LValueReference.h"
#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes a type which is dereferenceable to obtain an lvalue reference to another object.
	 */
	template <typename T>
	concept CDereferenceable =
		UE::CCompleteType<std::remove_reference_t<T>> &&
		requires(const T& Val)
		{
			{ *Val } -> UE::CLValueReference;
		};
}
