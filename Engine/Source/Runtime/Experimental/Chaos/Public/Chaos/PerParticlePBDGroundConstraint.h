// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "PerParticleRule.h"

namespace Chaos
{
class FPerParticlePBDGroundConstraint : public FPerParticleRule
{
  public:
	  FPerParticlePBDGroundConstraint(const FReal Height = 0)
	    : MHeight(Height) {}
	virtual ~FPerParticlePBDGroundConstraint() = default;

	inline void Apply(FPBDParticles& InParticles, const FReal Dt, const int32 Index) const override
	{
		if (InParticles.P(Index)[1] >= MHeight || InParticles.InvM(Index) == 0)
			return;
		InParticles.P(Index)[1] = MHeight;
	}

  private:
	FReal MHeight;
};

template<class T, int d>
using PerParticlePBDGroundConstraint UE_DEPRECATED(4.27, "Deprecated. this class is to be deleted, use FPerParticlePBDGroundConstraint instead") = FPerParticlePBDGroundConstraint;

}
