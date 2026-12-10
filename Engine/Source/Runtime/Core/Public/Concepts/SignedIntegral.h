// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes a signed integral type.  We use this instead of std::signed_integral because <concepts> isn't a well supported header yet.
	 */
	template <typename T>
	concept CSignedIntegral = std::is_integral_v<T> && std::is_signed_v<T>;
}
