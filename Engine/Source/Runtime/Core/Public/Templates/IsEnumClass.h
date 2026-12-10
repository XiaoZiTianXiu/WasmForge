// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/AndOrNot.h"

namespace UE::Core::Private::IsEnumClass
{
	template <typename T>
	struct TIsEnumConvertibleToInt
	{
		static char (&Resolve(int))[2];
		static char Resolve(...);

		enum { Value = sizeof(Resolve(T())) - 1 };
	};
}

/**
 * Traits class which tests if a type is an enum class.
 */
template <typename T>
struct TIsEnumClass
{ 
	enum { Value = ::TAndValue<__is_enum(T), ::TNot<::UE::Core::Private::IsEnumClass::TIsEnumConvertibleToInt<T>>>::Value };
};
