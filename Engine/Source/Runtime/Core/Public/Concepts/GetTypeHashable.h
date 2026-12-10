// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/TypeHash.h"

/**
 * Describes a type with a GetTypeHash overload.
 */
struct CGetTypeHashable {
	template <typename T>
	auto Requires(uint32& Result, const T& Val) -> decltype(
		Result = GetTypeHash(Val)
	);
};
