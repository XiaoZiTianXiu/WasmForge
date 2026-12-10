// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PBDRigidParticles.h"

void Chaos::EnsureSleepingObjectState(EObjectStateType ObjectState)
{
	// feasible for game to set a dynamic body to kinematic state then to sleeping state
	//ensure(ObjectState != EObjectStateType::Kinematic);
	ensure(ObjectState != EObjectStateType::Static);
}

template class Chaos::TPBDRigidParticles<Chaos::FReal, 3>;
