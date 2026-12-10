// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/EnumAsByteFwd.h"

/**
 * Traits classes and constants which test if a type is a TEnumAsByte.
 */

template <typename T> inline constexpr bool TIsTEnumAsByte_V                                = false;
template <typename T> inline constexpr bool TIsTEnumAsByte_V<               TEnumAsByte<T>> = true;
template <typename T> inline constexpr bool TIsTEnumAsByte_V<const          TEnumAsByte<T>> = true;
template <typename T> inline constexpr bool TIsTEnumAsByte_V<      volatile TEnumAsByte<T>> = true;
template <typename T> inline constexpr bool TIsTEnumAsByte_V<const volatile TEnumAsByte<T>> = true;

template <typename T>
struct TIsTEnumAsByte
{
	static constexpr bool Value = TIsTEnumAsByte_V<T>;
	static constexpr bool value = Value;
};
