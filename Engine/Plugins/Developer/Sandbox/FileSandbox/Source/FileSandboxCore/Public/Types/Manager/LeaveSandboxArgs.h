// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Types/Sandbox/PersistArgs.h"

namespace UE::FileSandboxCore
{
/** Describes how the session is supposed to be left. */
struct FLeaveSandboxArgs
{
	/** If set, this specifies the files that are supposed to be persisted, and how. */
	TOptional<FPersistArgs> PersistArgs;
};
}
