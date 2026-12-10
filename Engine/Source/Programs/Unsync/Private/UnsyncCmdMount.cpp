// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnsyncCmdMount.h"
#include "UnsyncMount.h"

namespace unsync {

int32
CmdMount(const FCmdMountOptions& Options)
{
	FMountedDirectory MountedDir;

	bool bOk = MountedDir.Mount(Options.Path);

	return bOk ? 0 : 1;
}

}  // namespace unsync
