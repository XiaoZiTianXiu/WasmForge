// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PhysicsObject.h"
#include "Chaos/PhysicsObjectInternal.h"
#include "Chaos/Framework/PhysicsProxyBase.h"

namespace Chaos
{
	void FPhysicsObjectDeleter::operator()(FPhysicsObjectHandle p)
	{
		delete p;
	}

	FPhysicsObjectUniquePtr FPhysicsObjectFactory::CreatePhysicsObject(IPhysicsProxyBase* InProxy, int32 InBodyIndex, const FName& InBodyName)
	{
		return FPhysicsObjectUniquePtr{new FPhysicsObject(InProxy, InBodyIndex, InBodyName)};
	}

	bool FPhysicsObject::IsValid() const
	{
		return Proxy != nullptr && !Proxy->GetMarkedDeleted();
	}
}