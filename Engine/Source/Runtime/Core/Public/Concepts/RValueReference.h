// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes an rvalue reference type.
	 */
	template <typename T>
	concept CRValueReference = std::is_rvalue_reference_v<T>;
}
