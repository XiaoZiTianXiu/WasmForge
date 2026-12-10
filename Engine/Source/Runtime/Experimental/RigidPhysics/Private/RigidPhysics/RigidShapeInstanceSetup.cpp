// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RigidPhysics/RigidShapeInstanceSetup.h"

#if UE_RIGIDPHYSICS_API_ENABLED

namespace UE::Physics
{
	static constexpr Chaos::EFilterFlags DefaultFilterFlags = Chaos::EFilterFlags::SimpleCollision | Chaos::EFilterFlags::ContactNotify | Chaos::EFilterFlags::ModifyContacts;

	FRigidShapeInstanceSetup::FRigidShapeInstanceSetup(const FAnyGeometry& InGeometry)
		: Geometry(InGeometry)
		, ShapeFilterData(Chaos::Filter::FShapeFilterBuilder::BuildBlockAll(DefaultFilterFlags))
	{
	}
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
