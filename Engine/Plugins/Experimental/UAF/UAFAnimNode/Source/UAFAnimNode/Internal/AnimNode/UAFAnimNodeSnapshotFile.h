// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"

#define UE_API UAFANIMNODE_API

struct FAnimNextExecuteContext;
struct FUAFAnimNodeStateSnapshot;

namespace UE::UAF
{
	/**
	 * Puts a captured anim node state snapshot on disk as its length-prefixed node data, and reads one back.
	 * The layout belongs to the build that wrote it, so a file is a debugging aid rather than an asset.
	 * Both report failures through ExecuteContext, attributing them to the unit that asked.
	 */

	// A relative path resolves against the project's Saved directory
	[[nodiscard]] UE_API bool SaveAnimNodeSnapshotToFile(FAnimNextExecuteContext& ExecuteContext, const FUAFAnimNodeStateSnapshot& InSnapshot, const FString& InFilePath);

	// OutSnapshot is only worth reading when this returns true: a read that fails partway through still
	// leaves bytes behind, and restoring from those would be restoring from a truncated snapshot
	[[nodiscard]] UE_API bool LoadAnimNodeSnapshotFromFile(FAnimNextExecuteContext& ExecuteContext, const FString& InFilePath, FUAFAnimNodeStateSnapshot& OutSnapshot);
}

#undef UE_API
