// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::FileSandboxCore
{
/** Flags for refreshing the sandbox instance. */
enum class ESandboxRefreshFlags : uint8
{
	None,
	
	/** Broadcast that the set of sandboxed file changes has changed. */
	BroadcastChanges = 1 << 0,
	/** The manifest file needs to be resaved. */
	UpdateManifest = 1 << 1
};
ENUM_CLASS_FLAGS(ESandboxRefreshFlags);
}