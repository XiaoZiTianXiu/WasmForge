// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnsyncCommon.h"
#include "UnsyncCore.h"

namespace unsync {

struct FCmdPatchOptions
{
	FPath Base;
	FPath Patch;
	FPath Output;
};

int32 CmdPatch(const FCmdPatchOptions& Options);

}  // namespace unsync
