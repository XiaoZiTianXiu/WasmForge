// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnsyncCommon.h"
#include "UnsyncCore.h"
#include "UnsyncRemote.h"

namespace unsync {

struct FCmdPushOptions
{
	FPath		Input;
	FRemoteDesc Remote;
};

int32 CmdPush(const FCmdPushOptions& Options);

}  // namespace unsync
