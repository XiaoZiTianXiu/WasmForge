// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/SoftsExternalForces.h"

#if CHAOS_DEBUG_DRAW
#include "Chaos/ChaosDebugDrawInterface.h"
#include "Chaos/Deformable/DeformableDebugDraw.h"
#endif

namespace Chaos::Softs
{
	FExternalForcesBase::FExternalForcesBase(const FSolverParticlesRange& Particles,
		const FSolverVec3& InGravity,
		const FSolverVec2& InGravityScale,
		const TConstArrayView<FRealSingle>& InGravityScaleMultipliers,
		const TArray<FSolverVec3>& InNormals)
		: Gravity(InGravity)
		, bApplyGravityScale(true)
		, GravityScale(InGravityScale, InGravityScaleMultipliers, Particles.GetRangeSize())
		, FictitiousAngularVelocity(0.f)
		, ReferenceSpaceLocation(0.f)
		, bUsePointBasedWindModel(false)
		, PointBasedWind(0.f)
		, LegacyWindAdaptation(0.f)
		, Normals(InNormals)
	{}

	FExternalForces::FExternalForces(const FSolverParticlesRange& Particles,
		const TArray<FSolverVec3>& InNormals,
		const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps,
		const FCollectionPropertyConstFacade& PropertyCollection)
		: Base(Particles,
			FSolverVec3((FSolverReal)0.f, (FSolverReal)0.f, DefaultGravityZOverride),
			FSolverVec2(GetWeightedFloatGravityScale(PropertyCollection, DefaultGravityScale)),
			WeightMaps.FindRef(GetGravityScaleString(PropertyCollection, GravityScaleName.ToString())),
			InNormals
			)
		, ParticleCount(Particles.GetRangeSize())
		, WorldGravityMultiplier((FSolverReal)1.f)
		, SolverGravity((FSolverReal)0.f, (FSolverReal)0.f, DefaultGravityZOverride)
		, bPerSoftBodyGravityOverrideEnabled(true)
		, FictitiousAngularVelocityNoScale(0.f)
		, UseGravityOverrideIndex(PropertyCollection)
		, GravityOverrideIndex(PropertyCollection)
		, GravityScaleIndex(PropertyCollection)
		, FictitiousAngularScaleIndex(PropertyCollection)
		, UsePointBasedWindModelIndex(PropertyCollection)
	{}

	void FExternalForces::SetSolverGravityProperties(const FSolverVec3& InSolverGravity, bool bInPerSoftBodyGravityOverrideEnabled)
	{
		SolverGravity = InSolverGravity;
		bPerSoftBodyGravityOverrideEnabled = bInPerSoftBodyGravityOverrideEnabled;
	}

	void FExternalForces::SetFictitiousForcesData(const FSolverVec3& InFictitiousAngularVelocityNoScale, const FSolverVec3& InReferenceSpaceLocation)
	{
		FictitiousAngularVelocityNoScale = InFictitiousAngularVelocityNoScale;
		ReferenceSpaceLocation = InReferenceSpaceLocation;
	}

	void FExternalForces::SetSolverWind(const FSolverVec3& SolverWind, const FSolverReal InLegacyWindAdaptation)
	{
		PointBasedWind = SolverWind;
		LegacyWindAdaptation = InLegacyWindAdaptation;
	}

	void FExternalForces::CalculateGravity(bool bUseGravityOverride, const FSolverVec3& GravityOverride)
	{
		bApplyGravityScale = !(bPerSoftBodyGravityOverrideEnabled && bUseGravityOverride);
		Gravity = (bApplyGravityScale ? SolverGravity : GravityOverride) * WorldGravityMultiplier;
	}

	void FExternalForcesBase::Apply(FSolverParticlesRange& Particles, const FSolverReal Dt) const
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FExternalForcesBase_Apply);
		FSolverVec3* const Acceleration = Particles.GetAcceleration().GetData();
		const FSolverReal* const InvM = Particles.GetInvM().GetData();
		const FSolverVec3* const X = Particles.XArray().GetData();
		const FSolverVec3* const V = Particles.GetV().GetData();
		const FSolverVec3* const N = Particles.GetConstArrayView(Normals).GetData();

		const bool bHasFictitiousForces = !FictitiousAngularVelocity.IsNearlyZero();

		const bool bHasPerParticleGravity = HasPerParticleGravity();
		const FSolverReal GravityScaleConstant = bApplyGravityScale ? (FSolverReal)GravityScale : (FSolverReal)1.f;
		const FSolverVec2& GravityScaleOffsetRange = GravityScale.GetOffsetRange();
		const FSolverReal* const GravityScaleMultipliers = GravityScale.GetMapValues().GetData();
		check(!bHasPerParticleGravity || (GravityScale.GetMapValues().Num() == Particles.GetRangeSize()));

		for (int32 Index = 0; Index < Particles.GetRangeSize(); ++Index)
		{
			if (InvM[Index] != (FSolverReal)0.)
			{
				const FSolverReal PerParticleGravityScale = bHasPerParticleGravity ? GravityScaleOffsetRange[0] + GravityScaleOffsetRange[1] * GravityScaleMultipliers[Index] :
					GravityScaleConstant;
				Acceleration[Index] = PerParticleGravityScale * Gravity;

				if (bHasFictitiousForces)
				{
					// Centrifugal force (*InvM to get acceleration)
					Acceleration[Index] -= FSolverVec3::CrossProduct(FictitiousAngularVelocity, FSolverVec3::CrossProduct(FictitiousAngularVelocity, X[Index] - ReferenceSpaceLocation));
				}
				if (bUsePointBasedWindModel)
				{
					const FSolverVec3 VelocityDelta = PointBasedWind - V[Index];
					FSolverVec3 Direction = VelocityDelta;
					if (Direction.Normalize())
					{
						// Scale by angle
						const FSolverReal DirectionDot = FSolverVec3::DotProduct(Direction, N[Index]);
						const FSolverReal ScaleFactor = FMath::Min(1.f, FMath::Abs(DirectionDot) * LegacyWindAdaptation);
						Acceleration[Index] += VelocityDelta * ScaleFactor;
					}
				}
			}
		}
	}

	void FExternalForcesBase::UpdateLinearSystem(const FSolverParticlesRange& Particles, const FSolverReal Dt, FEvolutionLinearSystem& LinearSystem) const
	{
		const FSolverReal* const InvM = Particles.GetInvM().GetData();
		const FSolverReal* const M = Particles.GetM().GetData();
		const FSolverVec3* const X = Particles.XArray().GetData();
		const FSolverVec3* const V = Particles.GetV().GetData();
		const FSolverVec3* const N = Particles.GetConstArrayView(Normals).GetData();

		const bool bHasFictitiousForces = !FictitiousAngularVelocity.IsNearlyZero();

		const bool bHasPerParticleGravity = HasPerParticleGravity();
		const FSolverReal GravityScaleConstant = bApplyGravityScale ? (FSolverReal)GravityScale : (FSolverReal)1.f;
		const FSolverVec2& GravityScaleOffsetRange = GravityScale.GetOffsetRange();
		const FSolverReal* const GravityScaleMultipliers = GravityScale.GetMapValues().GetData();
		check(!bHasPerParticleGravity || (GravityScale.GetMapValues().Num() == Particles.GetRangeSize()));

		for (int32 Index = 0; Index < Particles.GetRangeSize(); ++Index)
		{
			if (InvM[Index] != (FSolverReal)0.)
			{
				const FSolverReal PerParticleGravityScale = bHasPerParticleGravity ? GravityScaleOffsetRange[0] + GravityScaleOffsetRange[1] * GravityScaleMultipliers[Index] :
					GravityScaleConstant;
				FSolverVec3 Force = Gravity * M[Index] * PerParticleGravityScale;

				if (bHasFictitiousForces)
				{
					// Centrifugal force (*InvM to get acceleration)
					Force -= FSolverVec3::CrossProduct(FictitiousAngularVelocity, FSolverVec3::CrossProduct(FictitiousAngularVelocity, X[Index] - ReferenceSpaceLocation)) * M[Index];
				}
				if (bUsePointBasedWindModel)
				{
					const FSolverVec3 VelocityDelta = PointBasedWind - V[Index];
					FSolverVec3 Direction = VelocityDelta;
					if (Direction.Normalize())
					{
						// Scale by angle
						const FSolverReal DirectionDot = FSolverVec3::DotProduct(Direction, N[Index]);
						const FSolverReal ScaleFactor = FMath::Min(1.f, FMath::Abs(DirectionDot) * LegacyWindAdaptation);
						Force += VelocityDelta * ScaleFactor * M[Index];
					}
				}
				LinearSystem.AddForce(Particles, Force, Index, Dt);
			}
		}
	}

	FSolverVec3 FExternalForcesBase::GetScaledGravity(int32 ParticleIndex) const
	{
		const FSolverReal ParticleGravityScale = bApplyGravityScale ? (GravityScale.HasWeightMap() ? GravityScale[ParticleIndex] : GravityScale.GetLow()) : (FSolverReal)1.f;
		return Gravity * ParticleGravityScale;
	}

	void FExternalForces::SetProperties(const FCollectionPropertyConstFacade& PropertyCollection,
		const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps)
	{
		const bool bUseGravityOverride = UseGravityOverrideIndex != INDEX_NONE ? GetUseGravityOverride(PropertyCollection) : bDefaultUseGravityOverride;
		const FSolverVec3 GravityOverride = GravityOverrideIndex != INDEX_NONE ? FSolverVec3(GetGravityOverride(PropertyCollection)) :
			FSolverVec3(0.f, 0.f, DefaultGravityZOverride);
		CalculateGravity(bUseGravityOverride, GravityOverride);

		if (IsGravityScaleMutable(PropertyCollection))
		{
			const FSolverVec2 WeightedValue(GetWeightedFloatGravityScale(PropertyCollection));
			if (IsGravityScaleStringDirty(PropertyCollection))
			{
				const FString& WeightMapName = GetGravityScaleString(PropertyCollection);
				GravityScale = FPBDFlatWeightMap(WeightedValue, WeightMaps.FindRef(WeightMapName), ParticleCount);
			}
			else
			{
				GravityScale.SetWeightedValue(WeightedValue);
			}
		}

		const FSolverReal FictitiousAngularScale = FMath::Min((FSolverReal)2., FictitiousAngularScaleIndex != INDEX_NONE ? GetFictitiousAngularScale(PropertyCollection) : DefaultFictitiousAngularScale);

		FictitiousAngularVelocity = FictitiousAngularVelocityNoScale * FictitiousAngularScale;

		bUsePointBasedWindModel = UsePointBasedWindModelIndex != INDEX_NONE ? GetUsePointBasedWindModel(PropertyCollection) : bDefaultUsePointBasedWindModel;
	}

#if CHAOS_DEBUG_DRAW
	void FExternalForcesBase::DebugDrawFictitiousAngularForces(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const
	{
		Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		Draw.SetColor(FLinearColor::Red);
		for (int32 ParticleIndex = 0; ParticleIndex < Particles.GetRangeSize(); ++ParticleIndex)
		{
			if (!DeformableDebugDrawFilter::ShouldDrawParticle(Params.Filter, ParticleIndex))
			{
				continue;
			}
			const FSolverVec3& Pos = Particles.X(ParticleIndex);
			const FSolverVec3 CentrifugalAccel = -FSolverVec3::CrossProduct(
				FictitiousAngularVelocity, FSolverVec3::CrossProduct(FictitiousAngularVelocity, Pos - ReferenceSpaceLocation));
			const FVector WorldPos = DeformableDebugDraw::GetWorldPosition(Params, FVector(Pos));
			Draw.DrawLine(WorldPos, WorldPos + DeformableDebugDraw::GetWorldVector(Params, FVector(CentrifugalAccel)));
		}
	}
#endif
}
