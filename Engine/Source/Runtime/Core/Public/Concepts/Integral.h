// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes an integral type.  We use this instead of std::integral because <concepts> isn't a well supported header yet.
	 */
	template <typename T>
	concept CIntegral = std::is_integral_v<T>;
}
