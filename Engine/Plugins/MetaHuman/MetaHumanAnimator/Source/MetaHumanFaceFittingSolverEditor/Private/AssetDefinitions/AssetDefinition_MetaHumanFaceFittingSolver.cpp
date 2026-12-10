// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_MetaHumanFaceFittingSolver.h"
#include "MetaHumanFaceFittingSolver.h"
#include "MetaHumanCoreEditorModule.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_MetaHumanFaceFittingSolver)

FText UAssetDefinition_MetaHumanFaceFittingSolver::GetAssetDisplayName() const
{
	return NSLOCTEXT("MetaHuman", "MetaHumanFaceFittingSolverAssetName", "Face Fitting Solver");
}

FLinearColor UAssetDefinition_MetaHumanFaceFittingSolver::GetAssetColor() const
{
	return FColor::Orange;
}

TSoftClassPtr<UObject> UAssetDefinition_MetaHumanFaceFittingSolver::GetAssetClass() const
{
	return UMetaHumanFaceFittingSolver::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_MetaHumanFaceFittingSolver::GetAssetCategories() const
{
	return FModuleManager::GetModuleChecked<IMetaHumanCoreEditorModule>(TEXT("MetaHumanCoreEditor")).GetMetaHumanAdvancedAssetCategoryPath();
}
