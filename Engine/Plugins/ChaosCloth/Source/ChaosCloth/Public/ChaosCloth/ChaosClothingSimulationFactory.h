// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ClothingSimulationFactory.h"

#include "ChaosClothingSimulationFactory.generated.h"

UCLASS(MinimalAPI)
class UChaosClothingSimulationFactory final : public UClothingSimulationFactory
{
	GENERATED_BODY()
public:
	CHAOSCLOTH_API virtual IClothingSimulationInterface* CreateSimulation() const override;
	CHAOSCLOTH_API virtual void DestroySimulation(IClothingSimulationInterface* InSimulation) const override;
	CHAOSCLOTH_API virtual bool SupportsAsset(const UClothingAssetBase* InAsset) const override;

	CHAOSCLOTH_API virtual bool SupportsRuntimeInteraction() const override;
	CHAOSCLOTH_API virtual UClothingSimulationInteractor* CreateInteractor() override;

	CHAOSCLOTH_API virtual TArrayView<const TSubclassOf<UClothConfigBase>> GetClothConfigClasses() const override;
	CHAOSCLOTH_API const UEnum* GetWeightMapTargetEnum() const override;
};
