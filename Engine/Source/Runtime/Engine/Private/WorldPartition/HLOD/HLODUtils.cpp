// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/HLOD/HLODUtils.h"

#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"

namespace UE::Private::HLOD
{
	void RemoveCollisionData(UStaticMesh* InStaticMesh)
	{
		if (UBodySetup* BodySetup = InStaticMesh->GetBodySetup())
		{
			// To ensure a deterministic cook, save the current GUID and restore it below
			FGuid PreviousBodySetupGuid = BodySetup->BodySetupGuid;
			BodySetup->DefaultInstance.SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			BodySetup->bNeverNeedsCookedCollisionData = true;
			BodySetup->bHasCookedCollisionData = false;
			BodySetup->InvalidatePhysicsData();
			BodySetup->BodySetupGuid = PreviousBodySetupGuid;
		}
	}
}