// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/SameAs.h"

#include <type_traits>

namespace UE
{

/**
 * Concept which is satisfied if and only if T decays to the same type as U.
 */
template <typename T, typename U>
concept CDecaysTo = CSameAs<std::decay_t<T>, U>;

} // UE
