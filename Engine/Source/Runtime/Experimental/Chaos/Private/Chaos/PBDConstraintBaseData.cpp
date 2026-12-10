// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PBDConstraintBaseData.h"

namespace Chaos
{
	FConstraintBase::FConstraintBase(EConstraintType InType)
		: Type(InType)
		, Proxy(nullptr)
	{
	}

	bool FConstraintBase::IsValid() const
	{
		return Proxy != nullptr;
	}

	void FConstraintBase::SetProxy(IPhysicsProxyBase* InProxy)
	{
		Proxy = InProxy;
		if (Proxy)
		{
			if (FPhysicsSolverBase* PhysicsSolverBase = Proxy->GetSolver<FPhysicsSolverBase>())
			{
				PhysicsSolverBase->AddDirtyProxy(Proxy);
			}
		}
	}

} // Chaos

