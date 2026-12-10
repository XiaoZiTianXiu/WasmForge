// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConvertibleTo.h"

namespace UE
{

/**
 * Concept which describes convertibility of pointers from one subject type to another (i.e. safe upcast).
 */
template <typename From, typename To>
concept CPointerConvertibleTo = UE::CConvertibleTo<From*, To*>;

} // UE
