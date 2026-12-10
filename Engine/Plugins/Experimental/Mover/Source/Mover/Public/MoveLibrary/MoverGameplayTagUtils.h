// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameplayTagContainer.h"

#define UE_API MOVER_API

struct FMoverSyncState;
class UBaseMovementMode;

namespace UE::Mover
{
	/**
	 * Check a sync state for a gameplay tag: its movement mode, and its active movement features
	 *
	 * @param SyncState			The state to search
	 * @param ActiveMode		The mode registered for SyncState.MovementMode, or null if it couldn't be resolved. The caller must keep it alive for the duration of the call.
	 * @param TagToFind			Tag to check on the sync state
	 * @param bExactMatch		If true, the tag has to be exactly present, if false then TagToFind will include its parent tags while matching
	 *
	 * @return True if the TagToFind was found
	 */
	UE_API bool HasGameplayTagInSyncState(const FMoverSyncState& SyncState, const UBaseMovementMode* ActiveMode, FGameplayTag TagToFind, bool bExactMatch);

	/**
	 * Adds the gameplay tags of a sync state's movement mode, and of its active movement features, to OutTags.
	 *
	 * @param SyncState			The state to collect tags from
	 * @param ActiveMode		The mode registered for SyncState.MovementMode, or null if it couldn't be resolved. The caller must keep it alive for the duration of the call.
	 * @param OutTags			Container the tags are appended to
	 */
	UE_API void CollectGameplayTagsFromSyncState(const FMoverSyncState& SyncState, const UBaseMovementMode* ActiveMode, FGameplayTagContainer& OutTags);
}

#undef UE_API
