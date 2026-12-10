// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::Core::Private
{
	[[noreturn]] CORE_API void OnInvalidArrayNum(unsigned long long NewNum);
	[[noreturn]] CORE_API void OnInvalidSetNum  (unsigned long long NewNum);
}
