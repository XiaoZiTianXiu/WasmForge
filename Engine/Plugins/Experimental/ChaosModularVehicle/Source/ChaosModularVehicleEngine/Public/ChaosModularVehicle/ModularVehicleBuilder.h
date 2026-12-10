// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SimModule/SimModuleTree.h"

class UModularVehicleBaseComponent;

class FModularVehicleBuilder
{
public:

	static CHAOSMODULARVEHICLEENGINE_API void GenerateSimTree(UModularVehicleBaseComponent* ModularVehicle);
	static CHAOSMODULARVEHICLEENGINE_API void FixupTreeLinks(TUniquePtr<Chaos::FSimModuleTree>& SimModuleTree);
};
