// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/ClothAssetSKMSimulationEditorExtender.h"
#include "ChaosClothAsset/ClothAssetSKMClothingSimulation.h"

#define LOCTEXT_NAMESPACE "ChaosSimulationEditorExtender"

namespace UE::Chaos::ClothAsset
{
	FSKMSimulationEditorExtender::FSKMSimulationEditorExtender()
		: ::Chaos::FSimulationEditorExtender()
	{
	}

	FSKMSimulationEditorExtender::~FSKMSimulationEditorExtender() = default;

	UClass* FSKMSimulationEditorExtender::GetSupportedSimulationFactoryClass()
	{
		return UChaosClothAssetSKMClothingSimulationFactory::StaticClass();
	}

	FName FSKMSimulationEditorExtender::GetSectionName() const
	{
		return FName("ClothAsset_Visualizations");
	}

	FText FSKMSimulationEditorExtender::GetSectionHeadingText() const
	{
		return FText(LOCTEXT("ClothAssetVisualizationSection", "Cloth Asset Visualization"));
	}

	const ::Chaos::FClothVisualizationNoGC* FSKMSimulationEditorExtender::GetClothVisualization(const IClothingSimulationInterface* Simulation) const
	{
		return Simulation ? static_cast<const FSKMClothingSimulation*>(Simulation)->GetClothVisualization() : nullptr;
	}
}  // namespace UE::Chaos::ClothAsset

#undef LOCTEXT_NAMESPACE
