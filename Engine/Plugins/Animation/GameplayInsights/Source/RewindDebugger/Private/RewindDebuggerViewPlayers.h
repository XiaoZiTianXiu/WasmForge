// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "IGameplayProvider.h"
#include "Internationalization/Text.h"
#include "Math/Color.h"

/** Distinct PlayerIds in the recorded view timeline, in order of first appearance. Scans only events added since the last Update. */
struct FRewindDebuggerViewPlayers
{
	void Update(const IGameplayProvider::ViewTimeline& Timeline);
	void Reset();

	/** Color a player's frustum is drawn in; PlayerIndex is the position in PlayerIds. Cycles when there are more players than colors. */
	static FColor GetPlayerColor(int32 PlayerIndex);

	/** Name of GetPlayerColor(PlayerIndex), for labeling the player in menus. */
	static FText GetPlayerColorName(int32 PlayerIndex);

	TArray<uint64> PlayerIds;

private:
	uint64 NumEventsScanned = 0;
};
