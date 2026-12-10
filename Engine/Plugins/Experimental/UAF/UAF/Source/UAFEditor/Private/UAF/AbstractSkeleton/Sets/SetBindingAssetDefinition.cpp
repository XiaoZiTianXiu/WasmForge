// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Sets/SetBindingAssetDefinition.h"

#include "UAF/AbstractSkeleton/SetBindingEditor.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"

#define LOCTEXT_NAMESPACE "UE::UAF"

FText UAssetDefinition_AbstractSkeletonSetBinding::GetAssetDisplayName() const
{
	return LOCTEXT("SetBinding", "UAF Set Binding");
}

FLinearColor UAssetDefinition_AbstractSkeletonSetBinding::GetAssetColor() const
{
	return FLinearColor(FColor(119, 119, 21));
}

TSoftClassPtr<UObject> UAssetDefinition_AbstractSkeletonSetBinding::GetAssetClass() const
{
	return UAbstractSkeletonSetBinding::StaticClass();
}

EAssetCommandResult UAssetDefinition_AbstractSkeletonSetBinding::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (OpenArgs.OpenMethod == EAssetOpenMethod::Edit)
	{
		// The toolkit can edit only one asset.
		for (UAbstractSkeletonSetBinding* SetBinding : OpenArgs.LoadObjects<UAbstractSkeletonSetBinding>())
		{
			MakeShared<UE::UAF::Editor::FSetBindingEditor>()->InitEditor(SetBinding, OpenArgs.ToolkitHost);
		}
	}

	return EAssetCommandResult::Handled;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_AbstractSkeletonSetBinding::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("UAFSubMenu", "Animation Framework")) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
