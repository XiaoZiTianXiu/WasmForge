// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Declares.h"
#include "Chaos/PBDSoftsEvolutionFwd.h"
#include "Chaos/PBDFlatWeightMap.h"
#include "Chaos/PBDSoftsSolverParticles.h"
#include "Chaos/SoftsEvolutionLinearSystem.h"
#include "Chaos/SoftsSolverParticlesRange.h"
#include "Chaos/CollectionPropertyFacade.h"

namespace Chaos
{
	class FDebugDrawHandle;
}
struct FDeformableDebugDrawParams;

namespace Chaos::Softs
{
class FExternalForcesBase
{
public:
	CHAOS_API FExternalForcesBase(const FSolverParticlesRange& Particles,
		const FSolverVec3& InGravity,
		const FSolverVec2& InGravityScale,
		const TConstArrayView<FRealSingle>& InGravityScaleMultipliers,
		const TArray<FSolverVec3>& InNormals);

	virtual ~FExternalForcesBase() = default;

	CHAOS_API void Apply(FSolverParticlesRange& Particles, const FSolverReal Dt) const;

	CHAOS_API void UpdateLinearSystem(const FSolverParticlesRange& Particles, const FSolverReal Dt, FEvolutionLinearSystem& LinearSystem) const;

	bool UsePointBasedWindModel() const { return bUsePointBasedWindModel; }
	const FSolverVec3& GetGravity() const { return Gravity; }
	bool HasPerParticleGravity() const { return bApplyGravityScale && GravityScale.HasWeightMap(); }
	CHAOS_API FSolverVec3 GetScaledGravity(int32 ParticleIndex) const;
	const FSolverVec3& GetFictitiousAngularVelocity() const { return FictitiousAngularVelocity; }
	const FSolverVec3& GetReferenceSpaceLocation() const { return ReferenceSpaceLocation; }

#if CHAOS_DEBUG_DRAW
	CHAOS_API void DebugDrawFictitiousAngularForces(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const;
#endif
protected:
	FSolverVec3 Gravity; 
	bool bApplyGravityScale;
	FPBDFlatWeightMap GravityScale;
	FSolverVec3 FictitiousAngularVelocity;
	FSolverVec3 ReferenceSpaceLocation;
	bool bUsePointBasedWindModel;
	FSolverVec3 PointBasedWind;
	FSolverReal LegacyWindAdaptation;
	const TArray<FSolverVec3>& Normals;
};

class FExternalForces : public FExternalForcesBase
{
	typedef FExternalForcesBase Base;
public:
	static constexpr FSolverReal DefaultGravityScale = (FSolverReal)1.f;
	static constexpr FSolverReal DefaultGravityZOverride = (FSolverReal)-980.665f;
	static constexpr bool bDefaultUseGravityOverride = false;
	static constexpr FSolverReal DefaultFictitiousAngularScale = (FSolverReal)1.f;
	static constexpr bool bDefaultUsePointBasedWindModel = false;

	// We don't have the solver values at the time this is constructed. Need to SetProperties at least once after setting
	// data from the solver.
	CHAOS_API FExternalForces(const FSolverParticlesRange& Particles,
		const TArray<FSolverVec3>& InNormals,
		const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps,
		const FCollectionPropertyConstFacade& PropertyCollection);

	void SetWorldGravityMultiplier(FSolverReal InWorldGravityMultiplier) { WorldGravityMultiplier = InWorldGravityMultiplier; }
	CHAOS_API void SetSolverGravityProperties(const FSolverVec3& InSolverGravity, bool bInPerSoftBodyGravityOverrideEnabled);
	CHAOS_API void SetFictitiousForcesData(const FSolverVec3& InFictitiousAngularVelocityNoScale, const FSolverVec3& InReferenceSpaceLocation);
	CHAOS_API void SetSolverWind(const FSolverVec3& SolverWind, const FSolverReal InLegacyWindAdaptation);

	/** This should be called after all other data is set as it will populate the final base class values.*/
	CHAOS_API void SetProperties(const FCollectionPropertyConstFacade& PropertyCollection,
		const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps);
private:
	void CalculateGravity(bool bUseGravityOverride, const FSolverVec3& GravityOverride);
	const int32 ParticleCount;

	/** Gravity */
	// "World" level properties (this comes from a world-level CVar)
	FSolverReal WorldGravityMultiplier;

	// "Solver" level properties (set from Solver-level BP)
	FSolverVec3 SolverGravity;
	bool bPerSoftBodyGravityOverrideEnabled;

	/** Fictitious Forces */
	FSolverVec3 FictitiousAngularVelocityNoScale; // Without Scale parameter applied.

	UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(UseGravityOverride, bool);
	UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(GravityOverride, FVector3f);
	UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(GravityScale, float);
	UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(FictitiousAngularScale, float);
	UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(UsePointBasedWindModel, bool);
};
}
