// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoveLibrary/MoverGameplayTagUtils.h"
#include "LayeredMove.h"
#include "MovementMode.h"
#include "MovementModifier.h"
#include "MoverSimulationTypes.h"

namespace UE::Mover
{
	bool HasGameplayTagInSyncState(const FMoverSyncState& SyncState, const UBaseMovementMode* ActiveMode, FGameplayTag TagToFind, bool bExactMatch)
	{
		if (ActiveMode && ActiveMode->HasGameplayTag(TagToFind, bExactMatch))
		{
			return true;
		}

		for (auto ModifierIt = SyncState.MovementModifiers.GetActiveModifiersIterator(); ModifierIt; ++ModifierIt)
		{
			const TSharedPtr<FMovementModifierBase> Modifier = *ModifierIt;
			if (Modifier.IsValid() && Modifier->HasGameplayTag(TagToFind, bExactMatch))
			{
				return true;
			}
		}

		for (const TSharedPtr<FLayeredMoveBase>& LayeredMove : SyncState.LayeredMoves.GetActiveMoves())
		{
			if (LayeredMove.IsValid() && LayeredMove->HasGameplayTag(TagToFind, bExactMatch))
			{
				return true;
			}
		}

		return SyncState.LayeredMoveInstances.HasActiveMoveWithTag(TagToFind, bExactMatch)
			|| SyncState.InstancedMovementModifiers.HasActiveModifierWithTag(TagToFind, bExactMatch);
	}

	void CollectGameplayTagsFromSyncState(const FMoverSyncState& SyncState, const UBaseMovementMode* ActiveMode, FGameplayTagContainer& OutTags)
	{
		if (ActiveMode)
		{
			ActiveMode->GetGameplayTags(OutTags);
		}

		for (auto ModifierIt = SyncState.MovementModifiers.GetActiveModifiersIterator(); ModifierIt; ++ModifierIt)
		{
			const TSharedPtr<FMovementModifierBase> Modifier = *ModifierIt;
			if (Modifier.IsValid())
			{
				Modifier->GetGameplayTags(OutTags);
			}
		}

		for (const TSharedPtr<FLayeredMoveBase>& LayeredMove : SyncState.LayeredMoves.GetActiveMoves())
		{
			if (LayeredMove.IsValid())
			{
				LayeredMove->GetGameplayTags(OutTags);
			}
		}

		SyncState.LayeredMoveInstances.GetActiveMoveTags(OutTags);
		SyncState.InstancedMovementModifiers.GetActiveModifierTags(OutTags);
	}
}
