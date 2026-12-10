// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/PBDSpringConstraintsBase.h"

#if CHAOS_DEBUG_DRAW
#include "Chaos/ChaosDebugDrawInterface.h"
#include "Chaos/Deformable/DeformableDebugDraw.h"
#endif

namespace Chaos::Softs
{
	template<int32 Valence UE_REQUIRES_DEFINITION(Valence >= 2 && Valence <= 4)>
	FPBDSpringConstraintsBase::FPBDSpringConstraintsBase(
		const FSolverParticlesRange& Particles,
		const TArray<TVector<int32, Valence>>& InConstraints,
		const TConstArrayView<FRealSingle>& StiffnessMultipliers,
		const FSolverVec2& InStiffness,
		bool bTrimKinematicConstraints,
		FSolverReal MaxStiffness)
		: Constraints(TrimConstraints(InConstraints,
			[&Particles, bTrimKinematicConstraints](int32 Index0, int32 Index1)
			{
				return bTrimKinematicConstraints && Particles.InvM(Index0) == (FSolverReal)0. && Particles.InvM(Index1) == (FSolverReal)0.;
			}))
		, ParticleOffset(0)
		, ParticleCount(Particles.GetRangeSize())
		, Stiffness(
			InStiffness,
			StiffnessMultipliers,
			TConstArrayView<TVec2<int32>>(Constraints),
			ParticleOffset,
			ParticleCount,
			FPBDStiffness::DefaultTableSize,
			FPBDStiffness::DefaultParameterFitBase,
			MaxStiffness)
	{
		// Update distances
		Dists.SetNumUninitialized(Constraints.Num());
		CalculateRestLengths(Particles.XArray(), Dists);
	}
	template CHAOS_API FPBDSpringConstraintsBase::FPBDSpringConstraintsBase(const FSolverParticlesRange&, const TArray<TVector<int32, 2>>&, const TConstArrayView<FRealSingle>&, const FSolverVec2&, bool, FSolverReal);
	template CHAOS_API FPBDSpringConstraintsBase::FPBDSpringConstraintsBase(const FSolverParticlesRange&, const TArray<TVector<int32, 3>>&, const TConstArrayView<FRealSingle>&, const FSolverVec2&, bool, FSolverReal);

	template<int32 Valence UE_REQUIRES_DEFINITION(Valence >= 2 && Valence <= 4)>
	FPBDSpringConstraintsBase::FPBDSpringConstraintsBase(
		const FSolverParticles& Particles,
		int32 InParticleOffset,
		int32 InParticleCount,
		const TArray<TVector<int32, Valence>>& InConstraints,
		const TConstArrayView<FRealSingle>& StiffnessMultipliers,
		const FSolverVec2& InStiffness,
		bool bTrimKinematicConstraints,
		FSolverReal MaxStiffness)
		: Constraints(TrimConstraints(InConstraints,
			[&Particles, bTrimKinematicConstraints](int32 Index0, int32 Index1)
			{
				return bTrimKinematicConstraints && Particles.InvM(Index0) == (FSolverReal)0. && Particles.InvM(Index1) == (FSolverReal)0.;
			}))
		, ParticleOffset(InParticleOffset)
		, ParticleCount(InParticleCount)
		, Stiffness(
			InStiffness,
			StiffnessMultipliers,
			TConstArrayView<TVec2<int32>>(Constraints),
			ParticleOffset,
			ParticleCount,
			FPBDStiffness::DefaultTableSize,
			FPBDStiffness::DefaultParameterFitBase,
			MaxStiffness)
	{
		// Update distances
		Dists.SetNumUninitialized(Constraints.Num());
		CalculateRestLengths(Particles.XArray(), Dists);
	}
	template CHAOS_API FPBDSpringConstraintsBase::FPBDSpringConstraintsBase(const FSolverParticles&, int32, int32, const TArray<TVector<int32, 2>>&, const TConstArrayView<FRealSingle>&, const FSolverVec2&, bool, FSolverReal);
	template CHAOS_API FPBDSpringConstraintsBase::FPBDSpringConstraintsBase(const FSolverParticles&, int32, int32, const TArray<TVector<int32, 3>>&, const TConstArrayView<FRealSingle>&, const FSolverVec2&, bool, FSolverReal);

	void FPBDSpringConstraintsBase::CalculateRestLengths(const TConstArrayView<FSolverVec3>& Positions, const TArrayView<FSolverReal>& DistsToCompute) const
	{
		check(DistsToCompute.Num() == Constraints.Num());
		for (int32 Index = 0; Index < Constraints.Num(); ++Index)
		{
			DistsToCompute[Index] = (Positions[Constraints[Index][0]] - Positions[Constraints[Index][1]]).Size();
		}
	}

	template<typename SolverParticlesOrRange>
	FSolverVec3 FPBDSpringConstraintsBase::GetDelta(const SolverParticlesOrRange& Particles, const int32 ConstraintIndex, const FSolverReal ExpStiffnessValue) const
	{
		const auto& Constraint = Constraints[ConstraintIndex];
		const int32 i1 = Constraint[0];
		const int32 i2 = Constraint[1];

		if (Particles.InvM(i2) == (FSolverReal)0. && Particles.InvM(i1) == (FSolverReal)0.)
		{
			return FSolverVec3((FSolverReal)0.);
		}
		const FSolverReal CombinedMass = Particles.InvM(i2) + Particles.InvM(i1);

		const FSolverVec3& P1 = Particles.P(i1);
		const FSolverVec3& P2 = Particles.P(i2);
		FSolverVec3 Direction = P1 - P2;
		const FSolverReal Distance = Direction.SafeNormalize();

		const FSolverVec3 Delta = (Distance - Dists[ConstraintIndex]) * Direction;
		return ExpStiffnessValue * Delta / CombinedMass;
	}
	template FSolverVec3 FPBDSpringConstraintsBase::GetDelta<FSolverParticles>(const FSolverParticles& Particles, const int32 ConstraintIndex, const FSolverReal ExpStiffnessValue) const;
	template FSolverVec3 FPBDSpringConstraintsBase::GetDelta<FSolverParticlesRange>(const FSolverParticlesRange& Particles, const int32 ConstraintIndex, const FSolverReal ExpStiffnessValue) const;

#if CHAOS_DEBUG_DRAW
	void FPBDSpringConstraintsBase::DebugDraw(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const
	{
		Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		Draw.SetColor(DeformableDebugDraw::DynamicColor);
		for (int32 ConstraintIndex = 0; ConstraintIndex < Constraints.Num(); ++ConstraintIndex)
		{
			const TVec2<int32>& Constraint = Constraints[ConstraintIndex];
			if (!DeformableDebugDrawFilter::ShouldDrawEdge(Params.Filter, Constraint[0], Constraint[1]))
			{
				continue;
			}
			Draw.DrawLine(DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.X(Constraint[0]))), DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.X(Constraint[1]))));
		}
	}
#endif
}
