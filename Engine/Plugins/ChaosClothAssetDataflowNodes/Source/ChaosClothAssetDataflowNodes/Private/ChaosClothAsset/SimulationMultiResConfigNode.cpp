// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/SimulationMultiResConfigNode.h"
#include "Chaos/CollectionPropertyFacade.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SimulationMultiResConfigNode)

FChaosClothAssetSimulationMultiResConfigNode::FChaosClothAssetSimulationMultiResConfigNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: FChaosClothAssetSimulationBaseConfigNode(InParam, InGuid)
{
	RegisterCollectionConnections();
	RegisterInputConnection(&MultiResStiffness.WeightMap)
		.SetCanHidePin(true)
		.SetPinIsHidden(true);
	RegisterInputConnection(&MultiResVelocityTargetStiffness.WeightMap)
		.SetCanHidePin(true)
		.SetPinIsHidden(true);
}

void FChaosClothAssetSimulationMultiResConfigNode::AddProperties(FPropertyHelper& PropertyHelper) const
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS  // SetProperty functions are templated and cause deprecation warnings with the now deprecated v1
	if (bIsFineLOD)
	{
		PropertyHelper.SetProperty(this, &MultiResCoarseLODIndex);
		PropertyHelper.SetPropertyBool(this, &bMultiResUseXPBD);
		PropertyHelper.SetPropertyWeighted(this, &MultiResStiffness);
		PropertyHelper.SetPropertyWeighted(this, &MultiResVelocityTargetStiffness);
	}
	if (bIsCoarseMultiResLOD)
	{
		PropertyHelper.SetPropertyBool(this, &bIsCoarseMultiResLOD);
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

