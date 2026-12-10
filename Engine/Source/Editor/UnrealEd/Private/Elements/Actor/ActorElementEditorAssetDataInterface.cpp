// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Actor/ActorElementEditorAssetDataInterface.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Elements/Actor/ActorElementData.h"
#include "GameFramework/Actor.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Blueprint.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ActorElementEditorAssetDataInterface)

TArray<FAssetData> UActorElementEditorAssetDataInterface::GetAllReferencedAssetDatas(const FTypedElementHandle& InElementHandle, const FTypedElementAssetDataReferencedOptions& InOptions)
{
	TArray<FAssetData> AssetDatas;

	if (AActor* RawActorPtr = ActorElementDataUtil::GetActorFromHandle(InElementHandle))
	{
		TArray<UObject*> ReferencedContentObjects;
		RawActorPtr->GetReferencedContentObjects(ReferencedContentObjects);

		if (InOptions.OnlyTopLevelAsset())
		{
			UObject** BPObject = ReferencedContentObjects.FindByPredicate([](const UObject* InObject)
			{
				if (InObject && (InObject->IsA<UBlueprint>() || InObject->IsA<UBlueprintGeneratedClass>()))
				{
					return true;
				}
				return false;
			});
			
			if (BPObject)
			{
				AssetDatas.Add(FAssetData(*BPObject, FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering));
			}
		}

		if (AssetDatas.IsEmpty())
		{
			for (const UObject* ContentObject : ReferencedContentObjects)
			{
				FAssetData ObjectAssetData = FAssetData(ContentObject, FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering);
				if (ObjectAssetData.IsValid())
				{
					AssetDatas.Emplace(ObjectAssetData);
				}
			}

			TArray<FSoftObjectPath> SoftObjects;
			RawActorPtr->GetSoftReferencedContentObjects(SoftObjects);
			if (SoftObjects.Num())
			{
				IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();

				for (const FSoftObjectPath& SoftObject : SoftObjects)
				{
					FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(SoftObject);

					if (AssetData.IsValid())
					{
						AssetDatas.Add(AssetData);
					}
				}
			}
		}
	}

	return AssetDatas;
}
