// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"

#define UE_API CONTROLRIGDYNAMICS_API

//======================================================================================================================
struct FRigDynamicsObjectVersion
{
	enum Type
	{
		FirstVersion,
		ParticleExtraDamping,
		DynamicsTargetMode,
		GravityMultiplier,
		PlaneDefinition,
		PlaneExtents,
		Constraints,
		HelperStructs,
		BonePositionAndOrientationSetting,
		NoCollisionColliders,
		CollisionParticles,
		TargetModeFloat,
		SimulationSpace,
		ConeLimits,
		AngleLimit,
		ResetDetection,
		ParticleValueDisplay,
		ConstraintVisualization,
		AngleLimitVisualization,
		CollideWithColliders,
		ParticleDrag,
		DragSettings,
		Confiners,
		RemoveSolverLevelColliders,
		ConeLimitVisualization,
		TeleportFlags,
		ResetFlags,
		SimulationSpaceRegrouping,
		InertialForcePerTermAmounts,
		SimulationAdditionalDrag,
		EvaluationIntervalReset,
		AccelerationModeAndDamping,
		MotionScalingAndPerAxisClamps,
		ComponentTransformSource,

		// -----<new versions can be added above this line>-----
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	UE_API const static FGuid GUID;

private:
	FRigDynamicsObjectVersion() {}
};

#undef UE_API
