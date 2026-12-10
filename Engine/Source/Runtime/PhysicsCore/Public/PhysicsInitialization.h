// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "CoreMinimal.h"
#include "PhysicsCore.h"

namespace PhysDLLHelper
{
	/**
	 *	Load the required modules for PhysX
	 */
	PHYSICSCORE_API bool LoadPhysXModules(bool bLoadCooking);

	/**
	 *	Unload the required modules for PhysX
	 */
	PHYSICSCORE_API void UnloadPhysXModules();
}

bool PHYSICSCORE_API InitGamePhysCore();
void PHYSICSCORE_API TermGamePhysCore();