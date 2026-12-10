// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "SandboxInitArgs.h"

namespace UE::FileSandboxCore
{
/** Args for loading a pre-existing sandbox. */
struct FLoadSandboxByDirectoryArgs
{
	/** The root directory of the sandbox (i.e. the one containing the manifest file). */
	FString SandboxRootPath;
	
	/** Base arguments for instantiating the sandbox environment. */
	FSandboxInitArgs InitArgs;

	explicit FLoadSandboxByDirectoryArgs(FString InSandboxRootPath) : SandboxRootPath(MoveTemp(InSandboxRootPath))
	{
		check(!SandboxRootPath.IsEmpty());
	}
};
}
