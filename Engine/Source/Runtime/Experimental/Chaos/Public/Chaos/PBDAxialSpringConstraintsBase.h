// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// HEADER_UNIT_SKIP - Internal

#include "Chaos/Declares.h"
#include "Chaos/PBDSoftsEvolutionFwd.h"
#include "Chaos/PBDSoftsSolverParticles.h"
#include "Chaos/PBDStiffness.h"
#include "Chaos/SoftsSolverParticlesRange.h"
#include "Containers/Array.h"

namespace Chaos
{
	class FDebugDrawHandle;
}
struct FDeformableDebugDrawParams;

namespace Chaos::Softs
{

class FPBDAxialSpringConstraintsBase
{
public:

	CHAOS_API FPBDAxialSpringConstraintsBase(
		const FSolverParticlesRange& Particles,
		const TArray<TVec3<int32>>& InConstraints,
		const TConstArrayView<FRealSingle>& StiffnessMultipliers,
		const FSolverVec2& InStiffness,
		bool bTrimKinematicConstraints,
		FSolverReal MaxStiffness = FPBDStiffness::DefaultPBDMaxStiffness);

	CHAOS_API FPBDAxialSpringConstraintsBase(
		const FSolverParticles& Particles,
		int32 InParticleOffset,
		int32 InParticleCount,
		const TArray<TVec3<int32>>& InConstraints,
		const TConstArrayView<FRealSingle>& StiffnessMultipliers,
		const FSolverVec2& InStiffness,
		bool bTrimKinematicConstraints,
		FSolverReal MaxStiffness = FPBDStiffness::DefaultPBDMaxStiffness);

	virtual ~FPBDAxialSpringConstraintsBase() = default;

	void SetProperties(const FSolverVec2& InStiffness) { Stiffness.SetWeightedValue(InStiffness); }

	void ApplyProperties(const FSolverReal Dt, const int32 NumIterations) { Stiffness.ApplyPBDValues(Dt, NumIterations); }

	const TArray<TVec3<int32>>& GetConstraints() const { return Constraints; }
	const TArray<FSolverReal>& GetBarys() const { return Barys; }

#if CHAOS_DEBUG_DRAW
	CHAOS_API void DebugDraw(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const;
#endif

	void ResetRestLengths(const TConstArrayView<FSolverVec3>& Positions)
	{
		CalculateRestLengths(Positions, TArrayView<FSolverReal>(Dists));
	}

protected:

	CHAOS_API void CalculateRestLengths(const TConstArrayView<FSolverVec3>& Positions, const TArrayView<FSolverReal>& DistsToCompute) const;

	template<typename VectorType>
	inline VectorType GetSpringDiff(const VectorType& P1, const VectorType& P2, const VectorType& P3, const FSolverReal Bary) const
	{
		return P1 - ((P2 - P3) * Bary + P3);
	}

	template<typename SolverParticlesOrRange>
	FSolverVec3 GetDelta(const SolverParticlesOrRange& Particles, const int32 ConstraintIndex, const FSolverReal ExpStiffnessValue) const;

private:
	template<typename SolverParticlesOrRange>
	FSolverReal FindBary(const SolverParticlesOrRange& Particles, const int32 i1, const int32 i2, const int32 i3);

	template<typename Predicate>
	TArray<TVec3<int32>> TrimConstraints(const TArray<TVec3<int32>>& InConstraints, Predicate TrimPredicate)
	{
		TSet<TVec3<int32>> TrimmedConstraints;
		TrimmedConstraints.Reserve(InConstraints.Num());

		for (const TVec3<int32>& Constraint : InConstraints)
		{
			const int32 Index0 = Constraint[0];
			const int32 Index1 = Constraint[1];
			const int32 Index2 = Constraint[2];

			if (!TrimPredicate(Index0, Index1, Index2))
			{
				TrimmedConstraints.Add(
					Index0 <= Index1 ?
						Index1 <= Index2 ? TVec3<int32>(Index0, Index1, Index2) :
						Index0 <= Index2 ? TVec3<int32>(Index0, Index2, Index1) :
										   TVec3<int32>(Index2, Index0, Index1) :
					// Index1 < Index0
						Index0 <= Index2 ? TVec3<int32>(Index1, Index0, Index2) :
						Index1 <= Index2 ? TVec3<int32>(Index1, Index2, Index0) :
										   TVec3<int32>(Index2, Index1, Index0));
			}
		}
		return TrimmedConstraints.Array();
	}

	template<typename SolverParticlesOrRange>
	void Init(const SolverParticlesOrRange& Particles, bool bTrimKinematicConstraints);

protected:
	TArray<TVec3<int32>> Constraints;
	const int32 ParticleOffset;
	const int32 ParticleCount;
	TArray<FSolverReal> Barys;
	TArray<FSolverReal> Dists;
	FPBDStiffness Stiffness;
};

}  // End namespace Chaos::Softs
