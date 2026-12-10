// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

UE_DEPRECATED_HEADER(5.9, "Templates/IsArray.h is deprecated. Use the UE::CArray, UE::CBoundedArray and UE::CUnboundedArray concepts instead.")

/**
 * Traits class which tests if a type is a C++ array.
 */
template <typename T>           struct UE_DEPRECATED(5.9, "TIsArray is deprecated, use the UE::CArray concept instead.") TIsArray       { inline static constexpr bool Value = false; };
template <typename T>           struct UE_DEPRECATED(5.9, "TIsArray is deprecated, use the UE::CArray concept instead.") TIsArray<T[]>  { inline static constexpr bool Value = true;  };
template <typename T, uint32 N> struct UE_DEPRECATED(5.9, "TIsArray is deprecated, use the UE::CArray concept instead.") TIsArray<T[N]> { inline static constexpr bool Value = true;  };

/**
 * Traits class which tests if a type is a bounded C++ array.
 */
template <typename T>           struct UE_DEPRECATED(5.9, "TIsBoundedArray is deprecated, use the UE::CBoundedArray concept instead.") TIsBoundedArray { inline static constexpr bool Value = false; };
template <typename T, uint32 N> struct UE_DEPRECATED(5.9, "TIsBoundedArray is deprecated, use the UE::CBoundedArray concept instead.") TIsBoundedArray<T[N]> { inline static constexpr bool Value = true;  };

/**
 * Traits class which tests if a type is an unbounded C++ array.
 */
template <typename T> struct UE_DEPRECATED(5.9, "TIsUnboundedArray is deprecated, use the UE::CUnboundedArray concept instead.") TIsUnboundedArray { inline static constexpr bool Value = false; };
template <typename T> struct UE_DEPRECATED(5.9, "TIsUnboundedArray is deprecated, use the UE::CUnboundedArray concept instead.") TIsUnboundedArray<T[]> { inline static constexpr bool Value = true;  };
