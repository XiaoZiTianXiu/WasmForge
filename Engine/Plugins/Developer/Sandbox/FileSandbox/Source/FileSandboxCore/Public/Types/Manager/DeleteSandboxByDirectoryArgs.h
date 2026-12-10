// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::FileSandboxCore
{
/** Args for deleting sandbox by directory. */
struct FDeleteSandboxByDirectoryArgs
{
	/** The root directory of the sandbox (i.e. the one containing the manifest file). */
	FString Directory;

	FDeleteSandboxByDirectoryArgs(FString InDirectory) 
		: Directory(MoveTemp(InDirectory))
	{}
};
}