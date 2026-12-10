// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"
#include "SoftsSimulationSpace.generated.h"

UENUM()
enum struct EChaosSoftsSimulationSpace : uint8
{
	// World space
	WorldSpace = 0,

	// Component space
	ComponentSpace,

	// Top level bone for each cloth.
	ReferenceBoneSpace,
};

UENUM()
enum struct EChaosSoftsLocalDampingSpace : uint8
{
	// Calculated CoM (expensive)
	CenterOfMass = 0,

	// Top level bone for each cloth.
	ReferenceBoneSpace,

};