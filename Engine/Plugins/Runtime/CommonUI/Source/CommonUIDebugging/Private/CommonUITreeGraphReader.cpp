// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUITreeGraphReader.h"
#include "CommonUIQuery.h"
#include "Templates/UnrealTemplate.h"

namespace CommonUITreeGraphReader
{
	const TCHAR* const NoPIEMessage = TEXT("No PIE session is running. Start PIE, then press Start.");

	bool IsSessionRunning()
	{
		return CommonUIQuery::ResolvePIEGameInstance() != nullptr;
	}

	FCommonUITreeGraphReadResult ReadSnapshots()
	{
		FCommonUITreeGraphReadResult Result;

		if (!IsSessionRunning())
		{
			Result.bNoPIE = true;
			Result.Error = NoPIEMessage;
			return Result;
		}

		TArray<int32> PlayerIndices;
		if (!CommonUIQuery::ResolvePlayerIndices(INDEX_NONE, PlayerIndices, Result.Error))
		{
			return Result;
		}

		for (const int32 PlayerIndex : PlayerIndices)
		{
			FString PlayerError;
			// The graph is built from the snapshot's structured tree, so no player needs the text dump.
			FCommonUITreeSnapshot Snapshot = CommonUIQuery::BuildTreeSnapshot(PlayerIndex, /*bIncludeFullDump*/ false, PlayerError);
			if (!PlayerError.IsEmpty())
			{
				if (!Result.Error.IsEmpty())
				{
					Result.Error += TEXT("; ");
				}
				Result.Error += FString::Printf(TEXT("P%d: %s"), PlayerIndex, *PlayerError);
				Result.FailedPlayers.Add(PlayerIndex);
				continue;
			}
			Result.Snapshots.Add(MoveTemp(Snapshot));
		}

		return Result;
	}

	bool ReadPlayerExtras(int32 PlayerIndex, FCommonUIInputRoutingState& OutRouting, FCommonUIFocusState& OutFocus)
	{
		FString Error;
		FCommonUIInputRoutingState Routing = CommonUIQuery::BuildInputRoutingState(PlayerIndex, Error);
		if (!Error.IsEmpty())
		{
			return false;
		}

		FCommonUIFocusState Focus = CommonUIQuery::BuildFocusState(PlayerIndex, Error);
		if (!Error.IsEmpty())
		{
			return false;
		}

		OutRouting = MoveTemp(Routing);
		OutFocus = MoveTemp(Focus);
		return true;
	}
}
