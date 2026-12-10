// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreAssetMetadataProvider.h"
#include "IoStoreAssetMetadataRegistry.h"

namespace UE::IoStore
{

TMap<FName, FIoStorePriorityValue> FIoStoreAssetMetadataProvider::GetAssetContext(const FIoChunkId& ChunkId) const
{
	TMap<FName, FIoStorePriorityValue> Context;
	FIoStoreAssetMetadataRegistry::Get().GetMetadata(ChunkId, Context);
	return Context;
}

} // namespace UE::IoStore
