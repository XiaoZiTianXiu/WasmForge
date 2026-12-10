// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ModularSimulationCollection.cpp: FModularSimCollection methods.
=============================================================================*/

#include "ChaosModularVehicle/ModularSimCollection.h"

DEFINE_LOG_CATEGORY_STATIC(FModularSimCollectionLogging, Log, All);


// Attributes
const FName FModularSimCollection::SimModuleIndexAttribute("SimModuleIndex");

FModularSimCollection::FModularSimCollection()
	: FGeometryCollection()
{
	Construct();
}


void FModularSimCollection::Construct()
{
}


FModularSimCollection* FModularSimCollection::NewModularSimulationCollection()
{

	FModularSimCollection* Collection = new FModularSimCollection();
	FModularSimCollection::Init(Collection);
	return Collection;
}
FModularSimCollection* FModularSimCollection::NewModularSimulationCollection(const FTransformCollection& Base)
{
	FModularSimCollection* Collection = new FModularSimCollection();
	Collection->CopyMatchingAttributesFrom(Base);
	return Collection;
}

void FModularSimCollection::Init(FModularSimCollection* Collection)
{
	if (Collection)
	{
	}
}

void FModularSimCollection::GenerateSimTree()
{

}


