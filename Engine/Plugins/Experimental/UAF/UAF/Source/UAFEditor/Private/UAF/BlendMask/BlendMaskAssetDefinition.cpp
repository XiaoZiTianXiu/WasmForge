// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlendMaskAssetDefinition.h"

#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/BlendMask/BlendMaskEditorToolkit_Abstract.h"
#include "UAF/BlendMask/BlendMaskEditorToolkit_Skeleton.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlendMaskAssetDefinition)

#define LOCTEXT_NAMESPACE "UAFBlendMask"

FText UAssetDefinition_UAFBlendMask::GetAssetDisplayName() const
{
	return LOCTEXT("AssetDisplayName", "UAF Blend Mask");
}

FLinearColor UAssetDefinition_UAFBlendMask::GetAssetColor() const
{
	return FLinearColor(FColor::Yellow);
}

TSoftClassPtr<UObject> UAssetDefinition_UAFBlendMask::GetAssetClass() const
{
	return UUAFBlendMask::StaticClass();
}

EAssetCommandResult UAssetDefinition_UAFBlendMask::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (OpenArgs.OpenMethod == EAssetOpenMethod::Edit)
	{
		// Each toolkit can edit only one asset.
		// This definition serves both mask classes, so a direct caller can give a list with both types.
		for (UUAFBlendMask* Asset : OpenArgs.LoadObjects<UUAFBlendMask>())
		{
			if (UUAFSkeletonBlendMask* SkeletonBlendMask = Cast<UUAFSkeletonBlendMask>(Asset))
			{
				MakeShared<UE::UAF::FBlendMaskEditorToolkit_Skeleton>()->InitEditor(SkeletonBlendMask);
			}
			else
			{
				MakeShared<UE::UAF::FBlendMaskEditorToolkit_Abstract>()->InitEditor(CastChecked<UUAFAbstractBlendMask>(Asset));
			}
		}
	}

	return EAssetCommandResult::Handled;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_UAFBlendMask::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("UAFSubMenu", "Animation Framework")) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
