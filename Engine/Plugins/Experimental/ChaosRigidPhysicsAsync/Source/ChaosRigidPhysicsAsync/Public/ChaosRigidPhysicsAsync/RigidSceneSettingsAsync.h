// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RigidPhysics/RigidFwd.h"

#if UE_RIGIDPHYSICS_API_ENABLED

#include "ChaosSolverConfiguration.h"
#include "RigidPhysics/RigidSceneSettings.h"
#include "PhysicsCoreTypes.h"

namespace Chaos
{
	class FPBDRigidsSolver;
	class FSingleParticlePhysicsProxy;
}

namespace Chaos::Rigids::Async
{
	class UE_INTERNAL FRigidSceneSettingsAsync : public UE::Physics::IRigidSceneSettings
	{
	public:
		UE_RIGIDPHYSICS_RIGIDTYPED_DECL(CHAOSRIGIDPHYSICSASYNC_API, FRigidSceneSettingsAsync);

		// The fixed timestep to use when async physics is enabled
		float AsyncDt = -1.0f;

		// The threading mode
		EChaosThreadingMode ThreadingMode = EChaosThreadingMode::SingleThread;

		// Solver settings
		FChaosSolverConfiguration SolverConfig;
	};
}

#endif // UE_RIGIDPHYSICS_API_ENABLED