// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

namespace UE::UAF
{
	struct FInstanceTaskContext;

	// A task that can be queued on an instance
	using FInstanceTask = TFunction<void(const FInstanceTaskContext&)>;

	// A unique task that can be queued on an instance
	using FUniqueInstanceTask = TUniqueFunction<void(const FInstanceTaskContext&)>;
}
