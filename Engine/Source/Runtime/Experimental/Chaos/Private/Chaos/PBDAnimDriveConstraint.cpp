// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/PBDAnimDriveConstraint.h"
#include "Chaos/Framework/Parallel.h"
#include "Chaos/PBDSoftsSolverParticles.h"
#include "Chaos/SoftsSolverParticlesRange.h"

#if CHAOS_DEBUG_DRAW
#include "Chaos/ChaosDebugDrawInterface.h"
#include "Chaos/Deformable/DeformableDebugDraw.h"
#endif

namespace Chaos::Softs
{
	FPBDAnimDriveConstraint::FPBDAnimDriveConstraint(
		const int32 InParticleOffset,
		const int32 InParticleCount,
		const TArray<FSolverVec3>& InAnimationPositions,
		const TArray<FSolverVec3>& InAnimationVelocities,
		const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps,
		const FCollectionPropertyConstFacade& PropertyCollection)
		: AnimationPositions(InAnimationPositions)
		, AnimationVelocities(InAnimationVelocities)
		, ParticleOffset(InParticleOffset)
		, ParticleCount(InParticleCount)
		, Stiffness(
			FSolverVec2(GetWeightedFloatAnimDriveStiffness(PropertyCollection, 1.f)),
			WeightMaps.FindRef(GetAnimDriveStiffnessString(PropertyCollection, AnimDriveStiffnessName.ToString())),
			InParticleCount)
		, Damping(
			FSolverVec2(GetWeightedFloatAnimDriveDamping(PropertyCollection, 1.f)),
			WeightMaps.FindRef(GetAnimDriveDampingString(PropertyCollection, AnimDriveDampingName.ToString())),
			InParticleCount)
		, AnimDriveStiffnessIndex(PropertyCollection)
		, AnimDriveDampingIndex(PropertyCollection)
	{
	}

	FPBDAnimDriveConstraint::FPBDAnimDriveConstraint(
		const int32 InParticleOffset,
		const int32 InParticleCount,
		const TArray<FSolverVec3>& InAnimationPositions,
		const TArray<FSolverVec3>& /*InOldAnimationPositions*/,
		const TArray<FSolverVec3>& InAnimationVelocities,
		const TConstArrayView<FRealSingle>& StiffnessMultipliers,
		const TConstArrayView<FRealSingle>& DampingMultipliers)
		: AnimationPositions(InAnimationPositions)
		, AnimationVelocities(InAnimationVelocities)
		, ParticleOffset(InParticleOffset)
		, ParticleCount(InParticleCount)
		, Stiffness(FSolverVec2::UnitVector, StiffnessMultipliers, InParticleCount)
		, Damping(FSolverVec2::UnitVector, DampingMultipliers, InParticleCount)
		, AnimDriveStiffnessIndex(ForceInit)
		, AnimDriveDampingIndex(ForceInit)
	{
	}

	void FPBDAnimDriveConstraint::SetProperties(const FSolverVec2& InStiffness, const FSolverVec2& InDamping)
	{
		Stiffness.SetWeightedValue(InStiffness);
		Damping.SetWeightedValue(InDamping);
	}

	void FPBDAnimDriveConstraint::ApplyProperties(const FSolverReal Dt, const int32 NumIterations)
	{
		Stiffness.ApplyPBDValues(Dt, NumIterations);
		Damping.ApplyPBDValues(Dt, NumIterations);
	}

	void FPBDAnimDriveConstraint::SetProperties(
		const FCollectionPropertyConstFacade& PropertyCollection,
		const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps)
	{
		if (IsAnimDriveStiffnessMutable(PropertyCollection))
		{
			const FSolverVec2 WeightedValue(GetWeightedFloatAnimDriveStiffness(PropertyCollection));
			if (IsAnimDriveStiffnessStringDirty(PropertyCollection))
			{
				const FString& WeightMapName = GetAnimDriveStiffnessString(PropertyCollection);
				Stiffness = FPBDStiffness(WeightedValue, WeightMaps.FindRef(WeightMapName), ParticleCount);
			}
			else
			{
				Stiffness.SetWeightedValue(WeightedValue);
			}
		}
		if (IsAnimDriveDampingMutable(PropertyCollection))
		{
			const FSolverVec2 WeightedValue(GetWeightedFloatAnimDriveDamping(PropertyCollection));
			if (IsAnimDriveDampingStringDirty(PropertyCollection))
			{
				const FString& WeightMapName = GetAnimDriveDampingString(PropertyCollection);
				Damping = FPBDStiffness(WeightedValue, WeightMaps.FindRef(WeightMapName), ParticleCount);
			}
			else
			{
				Damping.SetWeightedValue(WeightedValue);
			}
		}
	}

#if CHAOS_DEBUG_DRAW
	void FPBDAnimDriveConstraint::DebugDraw(
		const FSolverParticlesRange& Particles,
		const TConstArrayView<FSolverVec3>& InAnimationPositions,
		const Chaos::FDebugDrawHandle& Handle,
		const FDeformableDebugDrawParams& Params) const
	{
		Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		const FSolverVec2 StiffnessRange = Stiffness.GetWeightedValue();
		const FSolverReal StiffnessOffset = StiffnessRange[0];
		const FSolverReal StiffnessDelta = StiffnessRange[1] - StiffnessRange[0];
		static const FLinearColor BaseColor = FLinearColor(FColor::Cyan);

		for (int32 ParticleIndex = 0; ParticleIndex < Particles.Size(); ++ParticleIndex)
		{
			if (!DeformableDebugDrawFilter::ShouldDrawParticle(Params.Filter, ParticleIndex))
			{
				continue;
			}
			const FSolverReal StiffnessValue = StiffnessOffset + Stiffness[ParticleIndex] * StiffnessDelta;
			Draw.SetColor(BaseColor * StiffnessValue);
			Draw.DrawLine(DeformableDebugDraw::GetWorldPosition(Params, FVector(InAnimationPositions[ParticleIndex])), DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.P(ParticleIndex))));
		}
	}
#endif

	template<typename SolverParticlesOrRange>
	void FPBDAnimDriveConstraint::ApplyHelper(SolverParticlesOrRange& Particles, const FSolverReal InStiffness, const FSolverReal InDamping, const FSolverReal Dt, const int32 Index, const FSolverVec3& AnimPosition, const FSolverVec3& AnimVelocity) const
	{
		const int32 ParticleIndex = ParticleOffset + Index;
		if (Particles.InvM(ParticleIndex) == (FSolverReal)0.)
		{
			return;
		}

		FSolverVec3& ParticlePosition = Particles.P(ParticleIndex);

		ParticlePosition -= InStiffness * (ParticlePosition - AnimPosition);

		const FSolverVec3 ParticleDisplacement = ParticlePosition - Particles.GetX(ParticleIndex);
		const FSolverVec3 AnimationDisplacement = (AnimVelocity) * Dt;
		const FSolverVec3 RelativeDisplacement = ParticleDisplacement - AnimationDisplacement;

		ParticlePosition -= InDamping * RelativeDisplacement;
	}

	template<typename SolverParticlesOrRange>
	void FPBDAnimDriveConstraint::Apply(SolverParticlesOrRange& InParticles, const FSolverReal Dt) const
	{
		SCOPE_CYCLE_COUNTER(STAT_PBD_AnimDriveConstraint);

		if (Stiffness.HasWeightMap())
		{
			if (Damping.HasWeightMap())
			{
				const TConstArrayView<FSolverVec3> AnimationPositionsView = GetConstArrayView(InParticles, AnimationPositions);
				const TConstArrayView<FSolverVec3> AnimationVelocitiesView = GetConstArrayView(InParticles, AnimationVelocities);
				PhysicsParallelFor(ParticleCount, [this, &InParticles, &Dt, &AnimationPositionsView, &AnimationVelocitiesView](int32 Index)  // TODO: profile needed for these parallel loop based on particle count
				{
					const FSolverReal ParticleStiffness = Stiffness[Index];
					const FSolverReal ParticleDamping = Damping[Index];
					ApplyHelper(InParticles, ParticleStiffness, ParticleDamping, Dt, Index, AnimationPositionsView[Index], AnimationVelocitiesView[Index]);
				});
			}
			else
			{
				const FSolverReal ParticleDamping = (FSolverReal)Damping;
				const TConstArrayView<FSolverVec3> AnimationPositionsView = GetConstArrayView(InParticles, AnimationPositions);
				const TConstArrayView<FSolverVec3> AnimationVelocitiesView = GetConstArrayView(InParticles, AnimationVelocities);
				PhysicsParallelFor(ParticleCount, [this, &InParticles, ParticleDamping, &Dt, &AnimationPositionsView, &AnimationVelocitiesView](int32 Index)
				{
					const FSolverReal ParticleStiffness = Stiffness[Index];
					ApplyHelper(InParticles, ParticleStiffness, ParticleDamping, Dt, Index, AnimationPositionsView[Index], AnimationVelocitiesView[Index]);
				});
			}
		}
		else
		{
			const FSolverReal ParticleStiffness = (FSolverReal)Stiffness;
			if (Damping.HasWeightMap())
			{
				const TConstArrayView<FSolverVec3> AnimationPositionsView = GetConstArrayView(InParticles, AnimationPositions);
				const TConstArrayView<FSolverVec3> AnimationVelocitiesView = GetConstArrayView(InParticles, AnimationVelocities);
				PhysicsParallelFor(ParticleCount, [this, &InParticles, &ParticleStiffness, &Dt, &AnimationPositionsView, &AnimationVelocitiesView](int32 Index)
				{
					const FSolverReal ParticleDamping = Damping[Index];
					ApplyHelper(InParticles, ParticleStiffness, ParticleDamping, Dt, Index, AnimationPositionsView[Index], AnimationVelocitiesView[Index]);
				});
			}
			else
			{
				const FSolverReal ParticleDamping = (FSolverReal)Damping;
				const TConstArrayView<FSolverVec3> AnimationPositionsView = GetConstArrayView(InParticles, AnimationPositions);
				const TConstArrayView<FSolverVec3> AnimationVelocitiesView = GetConstArrayView(InParticles, AnimationVelocities);
				PhysicsParallelFor(ParticleCount, [this, &InParticles, &ParticleStiffness, &ParticleDamping, &Dt, &AnimationPositionsView, &AnimationVelocitiesView](int32 Index)
				{
					ApplyHelper(InParticles, ParticleStiffness, ParticleDamping, Dt, Index, AnimationPositionsView[Index], AnimationVelocitiesView[Index]);
				});
			}
		}
	}

	template CHAOS_API void FPBDAnimDriveConstraint::Apply(FSolverParticles& InParticles, const FSolverReal Dt) const;
	template CHAOS_API void FPBDAnimDriveConstraint::Apply(FSolverParticlesRange& InParticles, const FSolverReal Dt) const;
}
