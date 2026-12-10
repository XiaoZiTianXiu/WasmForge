// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes a reference type - either lvalue or rvalue.
	 */
	template <typename T>
	concept CReference = std::is_reference_v<T>;
}
