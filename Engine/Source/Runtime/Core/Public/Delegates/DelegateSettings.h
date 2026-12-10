// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	#define USE_DELEGATE_TRYGETBOUNDFUNCTIONNAME 1
#else
	#define USE_DELEGATE_TRYGETBOUNDFUNCTIONNAME 0
#endif

