// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MergeActorsTool.h"
#include "Components/StaticMeshComponent.h"

bool FMergeActorsTool::GetReplaceSourceActors() const
{
	return bReplaceSourceActors;
}

void FMergeActorsTool::SetReplaceSourceActors(bool bInReplaceSourceActors)
{
	bReplaceSourceActors = bInReplaceSourceActors;
}

bool FMergeActorsTool::RunMergeFromSelection()
{
	TArray<TSharedPtr<FMergeComponentData>> SelectionData;
	BuildMergeComponentDataFromSelection(SelectionData, bAllowShapeComponents);

	if (SelectionData.Num() == 0)
	{
		return false;
	}

	FString PackageName;
	if (GetPackageNameForMergeAction(GetDefaultPackageName(), PackageName))
	{
		return RunMerge(PackageName, SelectionData);
	}
	else
	{
		return false;
	}
}

bool FMergeActorsTool::RunMergeFromWidget()
{
	FString PackageName;
	if (GetPackageNameForMergeAction(GetDefaultPackageName(), PackageName))
	{
		return RunMerge(PackageName, GetSelectedComponentsInWidget());
	}
	else
	{
		return false;
	}
}

bool HasAtLeastOneStaticMesh(const TArray<TSharedPtr<FMergeComponentData>>& ComponentsData)
{
	for (const TSharedPtr<FMergeComponentData>& ComponentData : ComponentsData)
	{
		if (!ComponentData->bShouldIncorporate)
			continue;

		const bool bIsMesh = (Cast<UStaticMeshComponent>(ComponentData->PrimComponent.Get()) != nullptr);

		if (bIsMesh)
			return true;
	}

	return false;
}

bool FMergeActorsTool::CanMergeFromSelection() const
{
	TArray<TSharedPtr<FMergeComponentData>> SelectedComponents;
	BuildMergeComponentDataFromSelection(SelectedComponents, bAllowShapeComponents);
	return HasAtLeastOneStaticMesh(SelectedComponents);
}

bool FMergeActorsTool::CanMergeFromWidget() const
{
	const TArray<TSharedPtr<FMergeComponentData>>& SelectedComponents = GetSelectedComponentsInWidget();
	return HasAtLeastOneStaticMesh(SelectedComponents);
}