// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/ParticleHandle.h"
#include "Chaos/PerParticleRule.h"

namespace Chaos
{

class FPerParticleInitForce : public FPerParticleRule
{
  public:
	FPerParticleInitForce() {}
	virtual ~FPerParticleInitForce() = default;

	inline void Apply(FDynamicParticles& InParticles, const FReal Dt, const int Index) const override
	{
		InParticles.Acceleration(Index) = FVec3(0);
	}

	inline void Apply(TRigidParticles<FReal, 3>& InParticles, const FReal Dt, const int Index) const override
	{
		InParticles.Acceleration(Index) = FVec3(0);
		InParticles.AngularAcceleration(Index) = FVec3(0);
	}

	inline void Apply(TTransientPBDRigidParticleHandle<FReal, 3>& Particle, const FReal Dt) const override
	{
		Particle.Acceleration() = FVec3(0);
		Particle.AngularAcceleration() = FVec3(0);
	}
};

template<class T, int d>
using TPerParticleInitForce UE_DEPRECATED(4.27, "Deprecated. this class is to be deleted, use FPerParticleInitForce instead") = FPerParticleInitForce;
}
