// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsObjectPhysicsCoreInterface.h"

#include "Chaos/PhysicsObjectInterface.h"
#include "PBDRigidsSolver.h"

FChaosScene* PhysicsObjectPhysicsCoreInterface::GetScene(TArrayView<const Chaos::FConstPhysicsObjectHandle> InObjects)
{
	Chaos::FPBDRigidsSolver* Solver = Chaos::FPhysicsObjectInterface::GetSolver(InObjects);
	if (!Solver)
	{
		return nullptr;
	}
	return reinterpret_cast<FChaosScene*>(Solver->PhysSceneHack);
}

FChaosScene* PhysicsObjectPhysicsCoreInterface::GetScene(const Chaos::FConstPhysicsObjectHandle InObject)
{
	Chaos::FPBDRigidsSolver* Solver = Chaos::FPhysicsObjectInterface::GetSolver(InObject);
	if (!Solver)
	{
		return nullptr;
	}
	return reinterpret_cast<FChaosScene*>(Solver->PhysSceneHack);
}
