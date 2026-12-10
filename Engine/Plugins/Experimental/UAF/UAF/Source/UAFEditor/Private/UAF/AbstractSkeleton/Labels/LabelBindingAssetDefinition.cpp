// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Labels/LabelBindingAssetDefinition.h"

#include "UAF/AbstractSkeleton/LabelBindingEditor.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"

#define LOCTEXT_NAMESPACE "UE::UAF::UAssetDefinition_AbstractSkeletonLabelBinding"

FText UAssetDefinition_AbstractSkeletonLabelBinding::GetAssetDisplayName() const
{
	return LOCTEXT("LabelBinding", "UAF Label Binding");
}

FLinearColor UAssetDefinition_AbstractSkeletonLabelBinding::GetAssetColor() const
{
	return FLinearColor(FColor(21, 119, 53));
}

TSoftClassPtr<UObject> UAssetDefinition_AbstractSkeletonLabelBinding::GetAssetClass() const
{
	return UAbstractSkeletonLabelBinding::StaticClass();
}

EAssetCommandResult UAssetDefinition_AbstractSkeletonLabelBinding::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (OpenArgs.OpenMethod == EAssetOpenMethod::Edit)
	{
		// The toolkit can edit only one asset.
		for (UAbstractSkeletonLabelBinding* LabelBinding : OpenArgs.LoadObjects<UAbstractSkeletonLabelBinding>())
		{
			MakeShared<UE::UAF::Editor::FLabelBindingEditor>()->InitEditor(LabelBinding, OpenArgs.ToolkitHost);
		}
	}

	return EAssetCommandResult::Handled;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_AbstractSkeletonLabelBinding::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("UAFSubMenu", "Animation Framework")) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
