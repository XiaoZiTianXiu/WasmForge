// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/ConstraintHandle.h"

#if CHAOS_CONSTRAINTHANDLE_DEBUG_ENABLED
// For debugging only
#include "Chaos/Collision/PBDCollisionConstraintHandle.h"
#endif

namespace Chaos
{
#if CHAOS_CONSTRAINTHANDLE_DEBUG_ENABLED
	void FConstraintHandleHolder::InitDebugData()
	{
		ConstraintType = nullptr;
		Particles[0] = nullptr;
		Particles[1] = nullptr;
		if (Handle != nullptr)
		{
			ConstraintType = &Handle->GetType();

			Particles[0] = Handle->GetConstrainedParticles()[0];
			Particles[1] = Handle->GetConstrainedParticles()[1];
		}
	}
#endif
}