// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PhysicsProxyHandle.h"

#include "Chaos/ParticleHandle.h"

namespace Chaos
{
	void FPhysicsProxyHandle::Set(FGeometryParticleHandle& ParticleHandle)
	{
		Set(ParticleHandle.PhysicsProxy());
	}
}
