// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PullPhysicsDataImp.h"

namespace Chaos
{

void FPullPhysicsData::Reset()
{
	DirtyRigids.Reset();
	DirtyRigidErrors.Reset();
	DirtyGeometryCollections.Reset();
	DirtyClusterUnions.Reset();
	DirtyJointConstraints.Reset();
	DirtyCharacterGroundConstraints.Reset();
}

}