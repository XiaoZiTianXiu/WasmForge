// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"

#define UE_API CONTROLRIGPHYSICS_API

//======================================================================================================================
struct FRigPhysicsObjectVersion
{
	enum Type
	{
		FirstVersion,
		SimulationSpaceRegrouping,    // FRigPhysicsSimulationSpaceSettings split into 4 structs
		ResetGatesSplit,              // bResetFromX gates added to FRigPhysicsSolverSettings
		WorldCollisionFilterFlags,    // bWorldCollisionInclude{Physics,Query,Probe} now serialized
		EvaluationIntervalReset,      // bResetFromEvaluationInterval + EvaluationIntervalThresholdForReset
		BodyDampingScaleByInverseMass,// bScaleDampingByInverseMass added to FRigPhysicsDynamics
		WorldCollisionExpiryFramesRemoved, // FRigPhysicsSolverSettings::WorldCollisionExpiryFrames removed
		MotionScalingAndPerAxisClamps,     // VerticalMotionScale -> per-axis scale + space; per-axis FVector clamps; ExternalVelocitySpace
		AngularClampsInDegrees,            // MaxAngularVelocity/Acceleration in FRigPhysicsSimulationSpaceMotion stored in deg/s, deg/s/s

		// -----<new versions can be added above this line>-----
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	UE_API const static FGuid GUID;

private:
	FRigPhysicsObjectVersion() {}
};

#undef UE_API
