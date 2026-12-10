// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Framework/TypedElementData.h"
#include "WorldPartition/WorldPartitionHandle.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"

#define UE_API TEDSEDITORCOMPATIBILITY_API

class FWorldPartitionActorDescInstance;
struct FTypedElementHandle;

namespace UE::Editor::DataStorage::UnloadedActor
{
	UE_API extern const FName NAME_ActorDesc;

	/**
	 * Element data that represents an unloaded actor (FWorldPartitionActorDescInstance)
	 */
	struct FActorDescElementData
	{
		UE_DECLARE_TYPED_ELEMENT_DATA_RTTI(FActorDescElementData, UE_API);

		FWorldPartitionHandle DescHandle;
	};

	/** Registers the FActorDescElementData type with the typed element registry. */
	UE_API void RegisterActorDescElementType();

	/** Returns a FTypedElementHandle for the given ActorDescInstance, creating one if needed. */
	UE_API FTypedElementHandle AcquireActorDescElementHandle(const FWorldPartitionActorDescInstance* Desc, const bool bAllowCreate = true);

	/** Destroys the owner element for the given ActorDescInstance, releasing the handle. */
	UE_API void DestroyActorDescElement(const FWorldPartitionActorDescInstance* Desc);

	/** Unregisters every remaining element owner. Call on plugin shutdown. */
	UE_API void CleanUpActorDescElementStore();

	/** Attempt to get the actor desc instance from the given element handle. */
	UE_API FWorldPartitionActorDescInstance* GetActorDescInstanceFromHandle(const FTypedElementHandle& InHandle, const bool bSilent = false);
}

template <>
inline FString GetTypedElementDebugId<UE::Editor::DataStorage::UnloadedActor::FActorDescElementData>(
	const UE::Editor::DataStorage::UnloadedActor::FActorDescElementData& InElementData)
{
	const FWorldPartitionActorDescInstance* ActorDesc = *InElementData.DescHandle;
	return ActorDesc ? FString::Printf(TEXT("ActorDesc:%s"), *ActorDesc->GetGuid().ToString()) : TEXT("null");
}

#undef UE_API
