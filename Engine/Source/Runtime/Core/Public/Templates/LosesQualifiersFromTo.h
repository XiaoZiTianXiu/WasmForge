// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/CopyQualifiersFromTo.h"
#include <type_traits>

/**
 * Tests if qualifiers are lost between one type and another, e.g.:
 *
 * TLosesQualifiersFromTo_V<const    T1,                T2> == true
 * TLosesQualifiersFromTo_V<volatile T1, const volatile T2> == false
 */
template <typename From, typename To>
struct TLosesQualifiersFromTo
{
	enum { Value = !std::is_same_v<TCopyQualifiersFromTo_T<From, To>, To> };
};

template <typename From, typename To>
inline constexpr bool TLosesQualifiersFromTo_V = TLosesQualifiersFromTo<From, To>::Value;
