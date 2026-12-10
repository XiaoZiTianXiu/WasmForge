// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClothingSimulationInterface.h"

//==============================================================================
// IClotingSimulationContext
//==============================================================================

IClothingSimulationContext::IClothingSimulationContext() = default;
IClothingSimulationContext::~IClothingSimulationContext() = default;

//==============================================================================
// IClothingSimulationInterface
//==============================================================================

IClothingSimulationInterface::IClothingSimulationInterface() = default;
IClothingSimulationInterface::~IClothingSimulationInterface() = default;

//==============================================================================
// IClothingSimulation
//==============================================================================

IClothingSimulation::IClothingSimulation()
{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	bIsLegacyInterface = true;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
}
IClothingSimulation::~IClothingSimulation() = default;
