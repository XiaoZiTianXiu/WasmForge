// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Sets/SetCollectionAssetDefinition.h"

#include "UAF/AbstractSkeleton/Sets/SetCollectionEditor.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"

#define LOCTEXT_NAMESPACE "UE::UAF"

FText UAssetDefinition_AbstractSkeletonSetCollection::GetAssetDisplayName() const
{
	return LOCTEXT("SetCollection", "UAF Set Collection");
}

FLinearColor UAssetDefinition_AbstractSkeletonSetCollection::GetAssetColor() const
{
	return FLinearColor(FColor(148, 148, 73));
}

TSoftClassPtr<UObject> UAssetDefinition_AbstractSkeletonSetCollection::GetAssetClass() const
{
	return UAbstractSkeletonSetCollection::StaticClass();
}

EAssetCommandResult UAssetDefinition_AbstractSkeletonSetCollection::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (OpenArgs.OpenMethod == EAssetOpenMethod::Edit)
	{
		// The toolkit can edit only one asset.
		for (UAbstractSkeletonSetCollection* SetCollection : OpenArgs.LoadObjects<UAbstractSkeletonSetCollection>())
		{
			MakeShared<UE::UAF::Editor::FSetCollectionEditorToolkit>()->InitEditor(SetCollection);
		}
	}

	return EAssetCommandResult::Handled;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_AbstractSkeletonSetCollection::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("UAFSubMenu", "Animation Framework")) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
