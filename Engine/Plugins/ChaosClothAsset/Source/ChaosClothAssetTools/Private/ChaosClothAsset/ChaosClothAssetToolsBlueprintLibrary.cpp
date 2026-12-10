// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/ChaosClothAssetToolsBlueprintLibrary.h"

#include "ChaosClothAsset/ClothAssetBase.h"
#include "ChaosClothAsset/ClothAssetSKMClothingAssetFactory.h"
#include "ClothingAssetBase.h"
#include "Engine/SkeletalMesh.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosClothAssetToolsBlueprintLibrary)

#define LOCTEXT_NAMESPACE "ChaosClothAssetToolsBlueprintLibrary"

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

UClothingAssetBase* UChaosClothAssetToolsBlueprintLibrary::CreateChaosClothingData(
	USkeletalMesh* SkeletalMesh,
	UChaosClothAssetBase* ChaosClothAsset,
	FName ClothingDataName,
	FString& OutErrorMessage)
{
	OutErrorMessage.Reset();

	if (!SkeletalMesh)
	{
		OutErrorMessage = TEXT("SkeletalMesh is null.");
		return nullptr;
	}

	if (!ChaosClothAsset)
	{
		OutErrorMessage = TEXT("ChaosClothAsset is null.");
		return nullptr;
	}

	// If the caller specified an explicit name, refuse (rather than uniquify) on collision so the script gets exactly the name it asked for or a clear failure.
	if (!ClothingDataName.IsNone() && StaticFindObjectFast(nullptr, SkeletalMesh, ClothingDataName) != nullptr)
	{
		OutErrorMessage = FString::Printf(TEXT("Cannot create clothing data '%s': an object with that name already exists on SkeletalMesh '%s'."),
			*ClothingDataName.ToString(),
			*SkeletalMesh->GetPathName()
		);
		return nullptr;
	}

	// Use the same factory the editor details-panel picker uses.
	UChaosClothAssetSKMClothingAssetFactory* const Factory = NewObject<UChaosClothAssetSKMClothingAssetFactory>();
	const TArray<UClothingAssetBase*> ClothingDataArray = Factory->CreateFromSourceAsset(SkeletalMesh, ChaosClothAsset);
	if (ClothingDataArray.Num() == 0 || !ClothingDataArray[0])
	{
		OutErrorMessage = FString::Printf(TEXT("Failed to create ClothingData for ChaosClothAsset '%s' for SkeletalMesh '%s'."),
			*ChaosClothAsset->GetPathName(),
			*SkeletalMesh->GetPathName()
		);
		return nullptr;
	}
	// The factory currently emits exactly one clothing data per source; guard against a future multi-wrapper return rather than silently leaking extras into the SKM's inner namespace.
	ensureMsgf(ClothingDataArray.Num() == 1, TEXT("Factory returned %d clothing data; only the first will be used."), ClothingDataArray.Num());
	UClothingAssetBase* const ClothingData = ClothingDataArray[0];

	// Honor an explicit name override. Collision was already rejected above, so this only changes the clothing data's default (source-asset-derived) name to the caller's choice.
	if (!ClothingDataName.IsNone() && ClothingData->GetFName() != ClothingDataName)
	{
		if (!ClothingData->Rename(*ClothingDataName.ToString(), SkeletalMesh, REN_DontCreateRedirectors))
		{
			OutErrorMessage = FString::Printf(TEXT("Failed to rename new clothing data entry to '%s' on SkeletalMesh '%s'."),
				*ClothingDataName.ToString(), *SkeletalMesh->GetPathName());
			return nullptr;
		}
	}

	return ClothingData;
}

#undef LOCTEXT_NAMESPACE
