// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterTypesVerification.h"

#include "Item/MetaHumanGroomPipeline.h"
#include "Item/MetaHumanOutfitPipeline.h"
#include "Item/MetaHumanSkeletalMeshPipeline.h"
#include "MetaHumanItemPipeline.h"
#include "MetaHumanWardrobeItem.h"

#include "ChaosOutfitAsset/OutfitAsset.h"
#include "ChaosOutfitAsset/SizedOutfitSource.h"
#include "GroomBindingAsset.h"
#include "MetaHumanAssetReport.h"
#include "MetaHumanItemEditorPipeline.h"
#include "ProjectUtilities/MetaHumanAssetManager.h"

#define LOCTEXT_NAMESPACE "MetaHumanCharacterTypesVerification"

namespace UE::MetaHuman::Private
{
const UMetaHumanWardrobeItem* GetWardrobeItem(TNotNull<const UObject*> Target, UMetaHumanAssetReport* Report)
{
	const UMetaHumanWardrobeItem* WardrobeItem = Cast<UMetaHumanWardrobeItem>(Target);
	if (!WardrobeItem)
	{
		Report->AddError({FText::Format(LOCTEXT("InvalidWardrobeItem", "The object {0} is not a valid Wardrobe Item"), FText::FromName(Target->GetFName()))});
	}
	return WardrobeItem;
}

void CheckPrincipalItem(TNotNull<const UMetaHumanWardrobeItem*> WardrobeItem, TNotNull<const UObject*> MainAsset, TNotNull<UMetaHumanAssetReport*> Report)
{
	FFormatNamedArguments Args;
	Args.Add(TEXT("WardrobeItemName"), FText::FromString(WardrobeItem->GetName()));
	Args.Add(TEXT("MainAssetName"), FText::FromString(MainAsset->GetName()));

	if (WardrobeItem->PrincipalAsset.Get() != MainAsset)
	{
		Report->AddError({FText::Format(LOCTEXT("WardrobeItemDoesNotReferencePrincipalAsset", "The WardrobeItem {WardrobeItemName} does not reference {MainAssetName} as its Principal Asset."), Args)});
	}
}

bool WardrobeItemHasClothingMask(TNotNull<const UMetaHumanWardrobeItem*> WardrobeItem)
{
	if(const UMetaHumanItemEditorPipeline* EditorPipeline = WardrobeItem->GetEditorPipeline())
	{
		// Use reflection to avoid a circular dependency on MetaHumanDefaultEditorPipeline.
		if (const FStructProperty* BodyHiddenFaceMapTextureProp = CastField<FStructProperty>(EditorPipeline->GetClass()->FindPropertyByName(TEXT("BodyHiddenFaceMapTexture"))))
		{
			if (FProperty* TextureProp = BodyHiddenFaceMapTextureProp->Struct->FindPropertyByName(TEXT("Texture")))
			{
				const void* StructValuePtr = BodyHiddenFaceMapTextureProp->ContainerPtrToValuePtr<void>(EditorPipeline);
				UTexture2D* Texture = nullptr;
				TextureProp->GetValue_InContainer(StructValuePtr, &Texture);
				if (Texture)
				{
					return true;
				}
			}
		}
	}

	return false;
}

void CheckClothingMask(TNotNull<const UMetaHumanWardrobeItem*> WardrobeItem, TNotNull<UMetaHumanAssetReport*> Report)
{
	if (!WardrobeItemHasClothingMask(WardrobeItem))
	{
		// 2000
		Report->AddWarning({FText::Format(LOCTEXT("MissingFaceCullingMap", "The WardrobeItem {0} does not have a Body Hidden Face Map set."), FText::FromName(WardrobeItem->GetFName())), WardrobeItem});
	}

}

}

void UMetaHumanCharacterTypesVerification::VerifyGroomWardrobeItem(TNotNull<const UObject*> Target, TNotNull<const UObject*> GroomBindingAsset, UMetaHumanAssetReport* Report)
{
	using namespace UE::MetaHuman::Private;

	const UMetaHumanWardrobeItem* WardrobeItem = GetWardrobeItem(Target, Report);
	if (!WardrobeItem)
	{
		return;
	}

	check(Cast<UGroomBindingAsset>(GroomBindingAsset));

	CheckPrincipalItem(WardrobeItem, GroomBindingAsset, Report);

	const TObjectPtr<const UMetaHumanItemPipeline> Pipeline = WardrobeItem->GetPipeline();

	if (!IsValid(Pipeline) || !Pipeline->GetClass()->IsChildOf(UMetaHumanGroomPipeline::StaticClass()))
	{
		Report->AddError({FText::Format(LOCTEXT("IncorrectGroomPipeline", "The WardrobeItem {0} should use a pipeline derived from UMetaHumanGroomPipeline or the default pipeline."), FText::FromName(WardrobeItem->GetFName()))});
	}
}
void UMetaHumanCharacterTypesVerification::VerifySkelMeshClothingWardrobeItem(TNotNull<const UObject*> Target, TNotNull<const UObject*> SkeletalMesh, UMetaHumanAssetReport* Report)
{
	using namespace UE::MetaHuman::Private;

	const UMetaHumanWardrobeItem* WardrobeItem = GetWardrobeItem(Target, Report);
	if (!WardrobeItem)
	{
		return;
	}

	check(Cast<USkeletalMesh>(SkeletalMesh));

	CheckPrincipalItem(WardrobeItem, SkeletalMesh, Report);

	const TObjectPtr<const UMetaHumanItemPipeline> Pipeline = WardrobeItem->GetPipeline();

	if (!IsValid(Pipeline) || !Pipeline->GetClass()->IsChildOf(UMetaHumanSkeletalMeshPipeline::StaticClass()))
	{
		Report->AddError({FText::Format(LOCTEXT("IncorrectSkelMeshPipeline", "The WardrobeItem {0} should use a pipeline derived from UMetaHumanSkeletalMeshPipeline or the default pipeline."), FText::FromName(WardrobeItem->GetFName()))});
	}
}
void UMetaHumanCharacterTypesVerification::VerifyOutfitWardrobeItem(TNotNull<const UObject*> Target, TNotNull<const UObject*> OutfitAsset, UMetaHumanAssetReport* Report)
{
	using namespace UE::MetaHuman::Private;

	const UMetaHumanWardrobeItem* WardrobeItem = GetWardrobeItem(Target, Report);
	if (!WardrobeItem)
	{
		return;
	}

	check(Cast<UChaosOutfitAsset>(OutfitAsset));

	CheckPrincipalItem(WardrobeItem, OutfitAsset, Report);
	CheckClothingMask(WardrobeItem, Report);

	const TObjectPtr<const UMetaHumanItemPipeline> Pipeline = WardrobeItem->GetPipeline();
	if (!IsValid(Pipeline) || !Pipeline->GetClass()->IsChildOf(UMetaHumanOutfitPipeline::StaticClass()))
	{
		Report->AddError({FText::Format(LOCTEXT("IncorrectOutfitPipeline", "The WardrobeItem {0} should use a pipeline derived from UMetaHumanOutfitPipeline or the default pipeline."), FText::FromName(WardrobeItem->GetFName()))});
	}
}

void UMetaHumanCharacterTypesVerification::VerifyOutfitAsset(TNotNull<const UObject*> Target, UMetaHumanAssetReport* Report)
{
	FFormatNamedArguments Args;
	Args.Add(TEXT("TargetName"), FText::FromName(Target->GetFName()));

	const UChaosOutfitAsset* OutfitAsset = Cast<UChaosOutfitAsset>(Target);
	if (!OutfitAsset)
	{
		return;
	}

	// 2006 All sizes have corresponding bodies
	TValueOrError<const FPropertyBagArrayRef, EPropertyBagResult> Result = OutfitAsset->GetDataflowInstance().GetVariables().GetArrayRef(TEXT("SizedOutfitSource"));

	if (Result.HasValue())
	{
		for (int32 SourceIndex = 0; SourceIndex < Result.GetValue().Num(); SourceIndex++)
		{
			Args.Add(TEXT("SourceIndex"), SourceIndex);
			const TValueOrError<FStructView, EPropertyBagResult> ItemResult = Result.GetValue().GetValueStruct(SourceIndex);
			if (ItemResult.HasValue())
			{
				FChaosSizedOutfitSource& OutfitSource = ItemResult.GetValue().Get<FChaosSizedOutfitSource>();
				if (OutfitSource.SourceBodyParts.IsEmpty())
				{
					Report->AddError({FText::Format(LOCTEXT("OutfitAssetMissingBodyParts", "The Asset {TargetName} is missing body parts for Sized Outfit Source {SourceIndex}."), Args)});
				}
				else
				{
					// 2007 Using garment construction bodies
					if (!OutfitSource.SourceBodyParts[0].GetName().EndsWith("CombinedSkelMesh"))
					{
						Report->AddWarning({FText::Format(LOCTEXT("OutfitAssetBodyPartsNotComplete", "Sized Outfit Source {SourceIndex} for {TargetName} may not be using a combined skel mesh (Body and Head)."), Args)});
					}

					// 2009 Source body is a full body metahuman (topo matches as well as skeleton)
				}
			}
		}
	}

	// Using garment construction bodies
}

void UMetaHumanCharacterTypesVerification::VerifyMetaHumanCharacterAsset(TNotNull<const UObject*> Target, UMetaHumanAssetReport* Report)
{
}

FClothingAssetDetails UMetaHumanCharacterTypesVerification::GetDetailsForClothingAsset(TNotNull<const UObject*> Target)
{
	using namespace UE::MetaHuman::Private;

	FClothingAssetDetails Details;
	if (const UChaosOutfitAsset* OutfitAsset = Cast<UChaosOutfitAsset>(Target))
	{
		TValueOrError<const FPropertyBagArrayRef, EPropertyBagResult> Result = OutfitAsset->GetDataflowInstance().GetVariables().GetArrayRef(TEXT("SizedOutfitSource"));

		if (Result.HasValue() && Result.GetValue().Num())
		{
			Details.bResizesWithBlendableBodies = true;
		}
	}

	UPackage* Package = Target->GetPackage();
	check(Package);
	FName WardrobeItemPackage = UMetaHumanAssetManager::GetWardrobeItemPackage(Package->GetFName());
	if (const UMetaHumanWardrobeItem* WardrobeItem = LoadObject<UMetaHumanWardrobeItem>(nullptr, *WardrobeItemPackage.ToString()))
	{
		Details.bHasClothingMask = WardrobeItemHasClothingMask(WardrobeItem);
	}
	return Details;
}

#undef LOCTEXT_NAMESPACE
