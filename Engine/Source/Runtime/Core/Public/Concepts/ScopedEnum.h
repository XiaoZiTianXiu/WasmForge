// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/ConvertibleTo.h"
#include "Concepts/Enum.h"

namespace UE
{
	/**
	 * Concept which describes a scoped enum type (aka. enum class).
	 */
	template <typename T>
	concept CScopedEnum = UE::CEnum<T> && !CConvertibleTo<T, int>;
}
