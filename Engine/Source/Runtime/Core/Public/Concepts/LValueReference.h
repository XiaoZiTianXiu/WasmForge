// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes an lvalue reference type.
	 */
	template <typename T>
	concept CLValueReference = std::is_lvalue_reference_v<T>;
}
