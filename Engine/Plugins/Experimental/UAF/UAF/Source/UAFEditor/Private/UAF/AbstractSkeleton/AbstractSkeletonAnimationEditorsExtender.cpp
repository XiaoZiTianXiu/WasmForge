// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AbstractSkeletonAnimationEditorsExtender.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Styling/AppStyle.h"
#include "AssetRegistry/AssetData.h"
#include "UAFStyle.h"

#define LOCTEXT_NAMESPACE "UE::UAF::AnimationEditorsAssetFamilyExtension_AbstractSkeleton"

TObjectPtr<UClass> UAnimationEditorsAssetFamilyExtension_SetBinding::GetAssetClass() const
{
	return UAbstractSkeletonSetBinding::StaticClass();
}

FText UAnimationEditorsAssetFamilyExtension_SetBinding::GetAssetTypeDisplayName() const
{
	return LOCTEXT("SetBinding_DisplayName", "Set Binding");
}

const FSlateBrush* UAnimationEditorsAssetFamilyExtension_SetBinding::GetAssetTypeDisplayIcon() const
{
	return FUAFStyle::Get().GetBrush("ClassIcon.AbstractSkeletonSetBinding");
}

void UAnimationEditorsAssetFamilyExtension_SetBinding::FindAssetsOfType(TArray<FAssetData>& OutAssets, const IAnimationEditorsAssetFamilyInterface& AssetFamilyInterface) const
{
	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	
	FARFilter Filter;
	Filter.bRecursiveClasses = false;
	Filter.ClassPaths.Add(UAbstractSkeletonSetBinding::StaticClass()->GetClassPathName());

	if (TObjectPtr<const USkeleton> SkeletonAsset = AssetFamilyInterface.GetAssetOfType<USkeleton>())
	{
		const FAssetData SkeletonAssetData = FAssetData(SkeletonAsset.Get(), true);
		if (SkeletonAssetData.IsValid())
		{
			Filter.TagsAndValues.Add(
				TEXT("Skeleton"),
				SkeletonAssetData.GetExportTextName());
		}
	}

	AssetRegistryModule.Get().GetAssets(Filter, OutAssets);
}

bool UAnimationEditorsAssetFamilyExtension_SetBinding::IsAssetCompatible(const FAssetData& InAssetData, const IAnimationEditorsAssetFamilyInterface& AssetFamilyInterface) const
{
	FAssetDataTagMapSharedView::FFindTagResult Result = InAssetData.TagsAndValues.FindTag(TEXT("Skeleton"));
	if (Result.IsSet())
	{
		if (TObjectPtr<const USkeleton> SkeletonAsset = AssetFamilyInterface.GetAssetOfType<USkeleton>())
		{
			const FAssetData SkeletonAssetData = FAssetData(SkeletonAsset.Get(), true);
			return Result.GetValue() == SkeletonAssetData.GetExportTextName();
		}
	}

	return false;
}

void UAnimationEditorsAssetFamilyExtension_SetBinding::FindCounterpartAssets(const UObject* InAsset, IAnimationEditorsAssetFamilyInterface& AssetFamilyInterface)
{
	TObjectPtr<USkeleton> Skeleton;

	if (const UAbstractSkeletonSetBinding* SetBinding = Cast<const UAbstractSkeletonSetBinding>(InAsset))
	{
		Skeleton = SetBinding->GetSkeleton();
	}

	if (AssetFamilyInterface.IsAssetTypeInFamily<USkeleton>())
	{
		AssetFamilyInterface.SetAssetOfType<USkeleton>(Skeleton);
	}

	if (AssetFamilyInterface.IsAssetTypeInFamilyAndUnassigned<USkeletalMesh>() && Skeleton)
	{
		AssetFamilyInterface.SetAssetOfType<USkeletalMesh>(Skeleton->GetPreviewMesh());
	}
};

void UAnimationEditorsAssetFamilyExtension_SetBinding::GetPosition(FName& OutBeforeClass, FName& OutAfterClass) const
{
	OutAfterClass = USkeleton::StaticClass()->GetFName();
	OutBeforeClass = USkeletalMesh::StaticClass()->GetFName();
}

TObjectPtr<UClass> UAnimationEditorsAssetFamilyExtension_LabelBinding::GetAssetClass() const
{
	return UAbstractSkeletonLabelBinding::StaticClass();
}

FText UAnimationEditorsAssetFamilyExtension_LabelBinding::GetAssetTypeDisplayName() const
{
	return LOCTEXT("LabelBinding_DisplayName", "Label Binding");
}

const FSlateBrush* UAnimationEditorsAssetFamilyExtension_LabelBinding::GetAssetTypeDisplayIcon() const
{
	return FUAFStyle::Get().GetBrush("ClassIcon.AbstractSkeletonLabelBinding");
}

void UAnimationEditorsAssetFamilyExtension_LabelBinding::FindAssetsOfType(TArray<FAssetData>& OutAssets, const IAnimationEditorsAssetFamilyInterface& AssetFamilyInterface) const
{
	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	FARFilter Filter;
	Filter.bRecursiveClasses = true;
	Filter.ClassPaths.Add(UAbstractSkeletonLabelBinding::StaticClass()->GetClassPathName());

	if (TObjectPtr<const USkeleton> SkeletonAsset = AssetFamilyInterface.GetAssetOfType<USkeleton>())
	{
		const FAssetData SkeletonAssetData = FAssetData(SkeletonAsset.Get(), true);
		if (SkeletonAssetData.IsValid())
		{
			Filter.TagsAndValues.Add(
				TEXT("Skeleton"),
				SkeletonAssetData.GetExportTextName());
		}
	}

	AssetRegistryModule.Get().GetAssets(Filter, OutAssets);
}

bool UAnimationEditorsAssetFamilyExtension_LabelBinding::IsAssetCompatible(const FAssetData& InAssetData, const IAnimationEditorsAssetFamilyInterface& AssetFamilyInterface) const
{
	FAssetDataTagMapSharedView::FFindTagResult Result = InAssetData.TagsAndValues.FindTag(TEXT("Skeleton"));
	if (Result.IsSet())
	{
		if (TObjectPtr<const USkeleton> SkeletonAsset = AssetFamilyInterface.GetAssetOfType<USkeleton>())
		{
			const FAssetData SkeletonAssetData = FAssetData(SkeletonAsset.Get(), true);
			return Result.GetValue() == SkeletonAssetData.GetExportTextName();
		}
	}

	return false;
}

void UAnimationEditorsAssetFamilyExtension_LabelBinding::FindCounterpartAssets(const UObject* InAsset, IAnimationEditorsAssetFamilyInterface& AssetFamilyInterface)
{
	TObjectPtr<USkeleton> Skeleton;

	if (const UAbstractSkeletonLabelBinding* LabelBinding = Cast<const UAbstractSkeletonLabelBinding>(InAsset))
	{
		Skeleton = LabelBinding->GetSkeleton();
	}

	if (AssetFamilyInterface.IsAssetTypeInFamily<USkeleton>())
	{
		AssetFamilyInterface.SetAssetOfType<USkeleton>(Skeleton);
	}

	if (AssetFamilyInterface.IsAssetTypeInFamilyAndUnassigned<USkeletalMesh>() && Skeleton)
	{
		AssetFamilyInterface.SetAssetOfType<USkeletalMesh>(Skeleton->GetPreviewMesh());
	}
};

void UAnimationEditorsAssetFamilyExtension_LabelBinding::GetPosition(FName& OutBeforeClass, FName& OutAfterClass) const
{
	OutAfterClass = UAbstractSkeletonSetBinding::StaticClass()->GetFName();
	OutBeforeClass = USkeletalMesh::StaticClass()->GetFName();
}

#undef LOCTEXT_NAMESPACE
