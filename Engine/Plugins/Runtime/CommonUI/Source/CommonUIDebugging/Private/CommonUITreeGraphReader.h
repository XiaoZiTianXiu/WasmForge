// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CommonUIDebuggingTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"

/** One read of every local player's activatable tree. */
struct FCommonUITreeGraphReadResult
{
	/** One snapshot per routed player, in session index order; empty on failure. */
	TArray<FCommonUITreeSnapshot> Snapshots;
	/** No PIE session to read; Error carries NoPIEMessage. */
	bool bNoPIE = false;
	/** Empty on success; a per-player failure keeps the other snapshots and lists that player below. */
	FString Error;
	/** Players still in the session whose snapshot could not be read this time. */
	TArray<int32> FailedPlayers;
};

/** The live side of the Tree Graph tab: reads the PIE session through CommonUIQuery. No Slate. */
namespace CommonUITreeGraphReader
{
	/** Error text when no PIE session is running; also the tab's empty state. */
	extern const TCHAR* const NoPIEMessage;

	/** Whether a PIE session exists, without reading it. */
	bool IsSessionRunning();

	/**
	 * One snapshot per routed player, each carrying that player's whole activatable tree. The active
	 * player's builds the graph; the others feed the player menu.
	 */
	FCommonUITreeGraphReadResult ReadSnapshots();

	/** Routing and focus state for one player; false, leaving the outputs untouched, if the player has no router. */
	bool ReadPlayerExtras(int32 PlayerIndex, FCommonUIInputRoutingState& OutRouting, FCommonUIFocusState& OutFocus);
}
