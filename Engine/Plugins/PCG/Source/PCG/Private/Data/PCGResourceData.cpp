// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGResourceData.h"

#include "Engine/AssetManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGResourceData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoResource, UPCGResourceData)

// @todo_pcg: A preferable API might be to hold the load handle as a member and provide functions to query the state.
TSharedPtr<FStreamableHandle> UPCGResourceData::RequestResourceLoad(bool bAsynchronous) const
{
	if (!bAsynchronous)
	{
		return UAssetManager::GetStreamableManager().RequestSyncLoad(GetResourcePath());
	}
	else
	{
		return UAssetManager::GetStreamableManager().RequestAsyncLoad(GetResourcePath(), nullptr);
	}
}
