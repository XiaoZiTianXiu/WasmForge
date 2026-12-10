// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes a pointer type.
	 */
	template <typename T>
	concept CPointer = std::is_pointer_v<T>;
}
