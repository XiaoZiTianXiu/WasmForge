// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCollection/GeometryCollectionAssetBroker.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"


UClass* FGeometryCollectionAssetBroker::GetSupportedAssetClass()
{
	return UGeometryCollection::StaticClass();
}

bool FGeometryCollectionAssetBroker::AssignAssetToComponent(UActorComponent* InComponent, UObject* InAsset)
{
	if (UGeometryCollectionComponent* GeometryCollectionComponent = Cast<UGeometryCollectionComponent>(InComponent))
	{
		UGeometryCollection* GeomCollection = Cast<UGeometryCollection>(InAsset);

		if ((GeomCollection != nullptr) || (InAsset == nullptr))
		{
			GeometryCollectionComponent->SetRestCollection(GeomCollection);

			return true;
		}
	}

	return false;
}

UObject* FGeometryCollectionAssetBroker::GetAssetFromComponent(UActorComponent* InComponent)
{
	if (UGeometryCollectionComponent* GeometryCollectionComponent = Cast<UGeometryCollectionComponent>(InComponent))
	{
		return (UObject*)GeometryCollectionComponent->GetRestCollection();
	}
	return nullptr;
}
