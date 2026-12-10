// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Labels/LabelCollectionAssetDefinition.h"

#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/Labels/LabelCollectionEditor.h"

#define LOCTEXT_NAMESPACE "UE::UAF"

FText UAssetDefinition_AbstractSkeletonLabelCollection::GetAssetDisplayName() const
{
	return LOCTEXT("LabelCollection", "UAF Label Collection");
}

FLinearColor UAssetDefinition_AbstractSkeletonLabelCollection::GetAssetColor() const
{
	return FLinearColor(FColor(73, 148, 98));
}

TSoftClassPtr<UObject> UAssetDefinition_AbstractSkeletonLabelCollection::GetAssetClass() const
{
	return UAbstractSkeletonLabelCollection::StaticClass();
}

EAssetCommandResult UAssetDefinition_AbstractSkeletonLabelCollection::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (OpenArgs.OpenMethod == EAssetOpenMethod::Edit)
	{
		// The toolkit can edit only one asset.
		for (UAbstractSkeletonLabelCollection* LabelCollection : OpenArgs.LoadObjects<UAbstractSkeletonLabelCollection>())
		{
			MakeShared<UE::UAF::Editor::FLabelCollectionEditorToolkit>()->InitEditor(LabelCollection);
		}
	}

	return EAssetCommandResult::Handled;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_AbstractSkeletonLabelCollection::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("UAFSubMenu", "Animation Framework")) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
