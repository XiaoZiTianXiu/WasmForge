// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosOutfitAsset/SizedOutfitSource.h"
#include "ChaosOutfitAsset/OutfitCollection.h"
#include "ChaosClothAsset/ClothAssetBase.h"

FString FChaosSizedOutfitSource::GetBodySizeName() const
{
	FString BodySizeName = SizeName;
	if (BodySizeName.IsEmpty())
	{
		// Use the skeletal mesh name if the size name is empty
		if (const TObjectPtr<const USkeletalMesh>* const SkeletalMesh = SourceBodyParts.FindByPredicate(
			[](const TObjectPtr<const USkeletalMesh>& SourceBodyPart) -> bool
			{
				return !!SourceBodyPart;
			}))
		{
			BodySizeName = SkeletalMesh->GetName();
		}
		else if (SourceAsset && SourceAsset->GetNumClothSimulationModels())
		{
			// Return "Default" if the source asset is valid and no body parts have been provided
			BodySizeName = UE::Chaos::OutfitAsset::DefaultBodySize.ToString();
		}
	}
	return BodySizeName;
}
