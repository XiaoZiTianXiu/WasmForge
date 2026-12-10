// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Chaos/PhysicsObject.h"
#include "Interfaces/IPhysicsComponent.h"
#include "UObject/WeakInterfacePtr.h"

struct FSafePhysicsObjectHandle
{
	TWeakInterfacePtr<IPhysicsComponent> Component;
	Chaos::FPhysicsObjectId BoneId;

	Chaos::FPhysicsObjectHandle Get() const
	{
		if (IPhysicsComponent* ComponentPtr = Component.Get())
		{
			return ComponentPtr->GetPhysicsObjectById(BoneId);
		}

		return nullptr;
	}
};
