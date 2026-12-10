// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/DataLayer/ExternalDataLayerAsset.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "AssetRegistry/AssetData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ExternalDataLayerAsset)

UExternalDataLayerAsset::UExternalDataLayerAsset(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DataLayerType = EDataLayerType::Runtime;
	bSupportsActorFilters = false;
}

#if WITH_EDITOR

void UExternalDataLayerAsset::OnCreated()
{
	Super::OnCreated();
	UID.Value = FExternalDataLayerUID::NewUID();
}

void UExternalDataLayerAsset::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
	UID.Value = FExternalDataLayerUID::NewUID();
}

namespace ExternalDataLayerAsset
{
	static const FName NAME_ExternalDataLayerUID("ExternalDataLayerUID");
};

void UExternalDataLayerAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);
	Context.AddTag(FAssetRegistryTag(ExternalDataLayerAsset::NAME_ExternalDataLayerUID, *UID.ToString(), FAssetRegistryTag::TT_Hidden));
}

bool UExternalDataLayerAsset::GetAssetRegistryInfoFromPackage(const FAssetData& InAsset, FExternalDataLayerUID& OutExternalDataLayerUID)
{
	FString Value;
	if (InAsset.GetTagValue(ExternalDataLayerAsset::NAME_ExternalDataLayerUID, Value))
	{
		return FExternalDataLayerUID::Parse(Value, OutExternalDataLayerUID);
	}
	return false;
}

#endif
