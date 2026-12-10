// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnsyncCommon.h"

namespace unsync {

struct FSyncFilter;

struct FCmdInfoOptions
{
	FPath			   InputA;
	FPath			   InputB;
	bool			   bListFiles = false;
	const FSyncFilter* SyncFilter = nullptr;
	bool			   bDecode = false;
};

int32 CmdInfo(const FCmdInfoOptions& Options);

}  // namespace unsync
