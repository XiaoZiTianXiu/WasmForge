// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Data/ObjectIds.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ObjectIds)

uint32 GetTypeHash(const FConcertObjectInStreamID& StreamObject)
{
	return HashCombineFast(GetTypeHash(StreamObject.Object), GetTypeHash(StreamObject.StreamId));
}

uint32 GetTypeHash(const FConcertReplicatedObjectId& StreamObject)
{
	return HashCombineFast(GetTypeHash(StreamObject.SenderEndpointId), GetTypeHash(static_cast<FConcertObjectInStreamID>(StreamObject)));
}
