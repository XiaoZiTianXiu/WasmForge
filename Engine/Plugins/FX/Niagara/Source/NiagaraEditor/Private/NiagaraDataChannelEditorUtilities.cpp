// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraDataChannelEditorUtilities.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Niagara::DataChannelEditorUtilities
{
	void ForEachDataChannelAsset(TFunctionRef<void(const FAssetData&)> Func)
	{
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
		IAssetTools& AssetTools = IAssetTools::Get();

		TArray<FAssetData> AllDataChannels;
		AssetRegistry.GetAssetsByClass(UNiagaraDataChannelAsset::StaticClass()->GetClassPathName(), AllDataChannels);
		for (const FAssetData& DataChannelAsset : AllDataChannels)
		{
			if (AssetTools.IsAssetVisible(DataChannelAsset, true))
			{
				Func(DataChannelAsset);
			}
		}
	}

	static bool GNeedsDataChannelLoad = true;
	static void EnsureDataChannelsLoaded()
	{
		if (!GNeedsDataChannelLoad)
		{
			return;
		}

		TArray<int32> PendingDataChannelLoadRequestIDs;
		ForEachDataChannelAsset(
			[&PendingDataChannelLoadRequestIDs](const FAssetData& DataChannelAsset)
			{
				const int32 RequestID = LoadPackageAsync(DataChannelAsset.PackageName.ToString());
				if (RequestID != INDEX_NONE)
				{
					PendingDataChannelLoadRequestIDs.Add(RequestID);
				}
			}
		);

		if (PendingDataChannelLoadRequestIDs.Num() > 0)
		{
			FlushAsyncLoading(PendingDataChannelLoadRequestIDs);
		}

		GNeedsDataChannelLoad = false;
	}

	void ForEachDataChannel(TFunctionRef<void(UNiagaraDataChannel*)> Func)
	{
		EnsureDataChannelsLoaded();
		UNiagaraDataChannel::ForEachDataChannel(Func);
	}
}
