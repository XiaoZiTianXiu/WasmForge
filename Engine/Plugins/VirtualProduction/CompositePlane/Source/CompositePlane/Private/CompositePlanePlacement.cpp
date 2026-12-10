// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositePlanePlacement.h"
#include "Engine/Blueprint.h"
#include "IPlacementModeModule.h"
#include "ActorFactories/ActorFactoryBlueprint.h"

#define LOCTEXT_NAMESPACE "FCompositePlaneModule"

void FCompositePlanePlacement::RegisterPlacement()
{
	UBlueprint* CompositePlane = Cast<UBlueprint>(FSoftObjectPath(TEXT("/CompositePlane/BP_CineCameraProj.BP_CineCameraProj")).TryLoad());
	if (CompositePlane == nullptr)
	{
		return;
	}

	IPlacementModeModule& PlacementModeModule = IPlacementModeModule::Get();
	const FPlacementCategoryInfo* Info = PlacementModeModule.GetRegisteredPlacementCategory(FName("Cinematic"));
	if (Info == nullptr)
	{
		return;
	}

	FPlaceableItem* BPPlacement = new FPlaceableItem(
		*UActorFactoryBlueprint::StaticClass(),
		FAssetData(CompositePlane, true),
		FName(""),
		FName(""),
		TOptional<FLinearColor>(),
		TOptional<int32>(),
		NSLOCTEXT("PlacementMode", "Composite Plane", "Composite Plane")
	);

	IPlacementModeModule::Get().RegisterPlaceableItem(Info->UniqueHandle, MakeShareable(BPPlacement));
}

void FCompositePlanePlacement::UnregisterPlacement()
{
	if (IPlacementModeModule::IsAvailable())
	{
		IPlacementModeModule::Get().UnregisterPlacementCategory(FName("Cinematic"));
	}
}

#undef LOCTEXT_NAMESPACE
