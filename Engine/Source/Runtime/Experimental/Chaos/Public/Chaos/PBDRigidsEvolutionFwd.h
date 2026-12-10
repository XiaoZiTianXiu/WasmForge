// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

namespace Chaos
{
	class FPBDRigidsEvolutionBase;

	class FPBDRigidsEvolutionGBF;

	//The default evolution used by unreal
	using FPBDRigidsEvolution = FPBDRigidsEvolutionGBF;

	class FPBDRigidsSolver;

	using FPBDRigidsSolver = FPBDRigidsSolver;

	class FEventManager;

	using FEventManager = FEventManager;
}

class FGeometryCollectionPhysicsProxy;