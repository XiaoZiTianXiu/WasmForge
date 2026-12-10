// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Chaos/PhysicsObject.h"

class FChaosScene;

class PhysicsObjectPhysicsCoreInterface
{
public:
	static PHYSICSCORE_API FChaosScene* GetScene(TArrayView<const Chaos::FConstPhysicsObjectHandle> InObjects);
	static PHYSICSCORE_API FChaosScene* GetScene(const Chaos::FConstPhysicsObjectHandle InObject);
};
