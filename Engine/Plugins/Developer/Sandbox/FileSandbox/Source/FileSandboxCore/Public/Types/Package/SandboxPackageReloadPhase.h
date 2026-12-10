// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::FileSandboxCore
{
/** Specifies a stage at which packages may be reloaded while sandboxed. */
enum class ESandboxPackageReloadPhase : uint8
{
	/** Sandbox is starting up and bringing files into the state of the sandbox.*/
	Startup,
	/** The engine is sandboxed and reloading files as part of an operation, e.g. reverting a change. */
	Sandboxed,
	/** Sandbox is shutting down and cleaning up packages. */
	Shutdown
};
}
