// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/PBDSphericalConstraint.h"
#include "Chaos/Deformable/DeformableDebugDraw.h"

#if CHAOS_DEBUG_DRAW
#include "Chaos/ChaosDebugDrawInterface.h"
#endif

#include "Chaos/PBDParticles.h"
#include "Chaos/PBDRigidParticles.h"
#include "Chaos/Framework/Parallel.h"
#include "ChaosStats.h"
#include "ChaosLog.h"
#if INTEL_ISPC
#include "PBDSphericalConstraint.ispc.generated.h"
#endif

#if INTEL_ISPC
#if !UE_BUILD_SHIPPING || USE_ISPC_KERNEL_CONSOLE_VARIABLES_IN_SHIPPING
bool bChaos_Spherical_ISPC_Enabled = CHAOS_SPHERICAL_ISPC_ENABLED_DEFAULT;
FAutoConsoleVariableRef CVarChaosSphericalISPCEnabled(TEXT("p.Chaos.Spherical.ISPC"), bChaos_Spherical_ISPC_Enabled, TEXT("Whether to use ISPC optimizations in spherical constraints"));
#endif

static_assert(sizeof(ispc::FVector4f) == sizeof(Chaos::Softs::FPAndInvM), "sizeof(ispc::FVector4f) != sizeof(Chaos::Softs::FPAndInvM)");
#endif

namespace Chaos::Softs {

void FPBDSphericalConstraint::SetProperties(
	const FCollectionPropertyConstFacade& PropertyCollection,
	const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps,
	FSolverReal MeshScale)
{
	if (IsMaxDistanceMutable(PropertyCollection))
	{
		const FSolverVec2 WeightedFloatMaxDistance(FVector2f::Max(GetWeightedFloatMaxDistance(PropertyCollection), FVector2f::ZeroVector));
		MaxDistanceBase = WeightedFloatMaxDistance[0];
		MaxDistanceRange = WeightedFloatMaxDistance[1] - MaxDistanceBase;

		if (IsMaxDistanceStringDirty(PropertyCollection))
		{
			SphereRadii = WeightMaps.FindRef(GetMaxDistanceString(PropertyCollection));
		}
	}

	SetScale(MeshScale);
}

template<typename SolverParticlesOrRange>
void FPBDSphericalConstraint::ApplyHelperISPC(SolverParticlesOrRange& Particles, const FSolverReal /*Dt*/) const
{
	check(bRealTypeCompatibleWithISPC);
	const TConstArrayView<FSolverVec3> AnimationPositionsView = Particles.GetConstArrayView(AnimationPositions);

#if INTEL_ISPC
	if (SphereRadii.Num() == ParticleCount)
	{
		ispc::ApplySphericalConstraintsWithMap(
			(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
			(const ispc::FVector3f*)AnimationPositionsView.GetData(),
			SphereRadii.GetData(),
			MaxDistanceBase * GetScale(),
			MaxDistanceRange * GetScale(),
			ParticleOffset,
			ParticleCount);
	}
	else
	{
		ispc::ApplySphericalConstraintsWithoutMap(
			(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
			(const ispc::FVector3f*)AnimationPositionsView.GetData(),
			MaxDistanceBase * GetScale(),
			ParticleOffset,
			ParticleCount);
	}
#endif
}
template CHAOS_API void FPBDSphericalConstraint::ApplyHelperISPC(FSolverParticles& Particles, const FSolverReal /*Dt*/) const;
template CHAOS_API void FPBDSphericalConstraint::ApplyHelperISPC(FSolverParticlesRange& Particles, const FSolverReal /*Dt*/) const;

void FPBDSphericalBackstopConstraint::SetProperties(
	const FCollectionPropertyConstFacade& PropertyCollection,
	const TMap<FString, TConstArrayView<FRealSingle>>& WeightMaps,
	FSolverReal MeshScale)
{
	if (IsBackstopRadiusMutable(PropertyCollection))
	{
		const FSolverVec2 WeightedFloatBackstopRadius(FVector2f::Max(GetWeightedFloatBackstopRadius(PropertyCollection), FVector2f::ZeroVector));
		BackstopRadiusBase = (FSolverReal)WeightedFloatBackstopRadius[0];
		BackstopRadiusRange = (FSolverReal)WeightedFloatBackstopRadius[1] - BackstopRadiusBase;

		if (IsBackstopRadiusStringDirty(PropertyCollection))
		{
			SphereRadii = WeightMaps.FindRef(GetBackstopRadiusString(PropertyCollection));
		}

		// Update enable status using the radius property
		SetEnabled(IsBackstopRadiusEnabled(PropertyCollection));
	}

	if (IsBackstopDistanceMutable(PropertyCollection))
	{
		const FSolverVec2 WeightedFloatBackstopDistance(GetWeightedFloatBackstopDistance(PropertyCollection));  // Unlike radius, distance can be negative
		BackstopDistanceBase = WeightedFloatBackstopDistance[0];
		BackstopDistanceRange = WeightedFloatBackstopDistance[1] - BackstopDistanceBase;

		if (IsBackstopDistanceStringDirty(PropertyCollection))
		{
			SphereOffsetDistances = WeightMaps.FindRef(GetBackstopDistanceString(PropertyCollection));
		}
	}

	SetScale(MeshScale);
}

void FPBDSphericalBackstopConstraint::ApplyLegacyHelperISPC(FSolverParticlesRange& Particles, const FSolverReal /*Dt*/) const
{
	check(bRealTypeCompatibleWithISPC);

	const TConstArrayView<FSolverVec3> AnimationPositionsView = bMeshUseGlobalIndexation ? Particles.GetConstArrayView(AnimationPositions) : TConstArrayView<FSolverVec3>(AnimationPositions);
	const TConstArrayView<FSolverVec3> AnimationNormalsView = bMeshUseGlobalIndexation ? Particles.GetConstArrayView(AnimationNormals) : TConstArrayView<FSolverVec3>(AnimationNormals);
#if INTEL_ISPC
	if (SphereRadii.Num() == ParticleCount)
	{
		if (SphereOffsetDistances.Num() == ParticleCount)
		{
			ispc::ApplyLegacySphericalBackstopConstraintsWithMaps(
				(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
				(const ispc::FVector3f*)AnimationPositionsView.GetData(),
				(const ispc::FVector3f*)AnimationNormalsView.GetData(),
				SphereOffsetDistances.GetData(),
				SphereRadii.GetData(),
				BackstopDistanceBase * GetScale(),
				BackstopDistanceRange * GetScale(),
				BackstopRadiusBase * GetScale(),
				BackstopRadiusRange * GetScale(),
				0,
				ParticleCount);
		}
		else
		{
			ispc::ApplyLegacySphericalBackstopConstraintsWithRadiusMap(
				(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
				(const ispc::FVector3f*)AnimationPositionsView.GetData(),
				(const ispc::FVector3f*)AnimationNormalsView.GetData(),
				SphereRadii.GetData(),
				BackstopDistanceBase * GetScale(),
				BackstopRadiusBase * GetScale(),
				BackstopRadiusRange * GetScale(),
				0,
				ParticleCount);
		}
	}
	else if (SphereOffsetDistances.Num() == ParticleCount)
	{
		ispc::ApplyLegacySphericalBackstopConstraintsWithDistanceMap(
			(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
			(const ispc::FVector3f*)AnimationPositionsView.GetData(),
			(const ispc::FVector3f*)AnimationNormalsView.GetData(),
			SphereOffsetDistances.GetData(),
			BackstopDistanceBase * GetScale(),
			BackstopDistanceRange * GetScale(),
			BackstopRadiusBase * GetScale(),
			0,
			ParticleCount);
	}
	else
	{
		ispc::ApplyLegacySphericalBackstopConstraintsWithoutMaps(
			(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
			(const ispc::FVector3f*)AnimationPositionsView.GetData(),
			(const ispc::FVector3f*)AnimationNormalsView.GetData(),
			BackstopDistanceBase * GetScale(),
			BackstopRadiusBase * GetScale(),
			0,
			ParticleCount);
	}
#endif
}

void FPBDSphericalBackstopConstraint::ApplyHelperISPC(FSolverParticlesRange& Particles, const FSolverReal /*Dt*/) const
{
	check(bRealTypeCompatibleWithISPC);

	const TConstArrayView<FSolverVec3> AnimationPositionsView = bMeshUseGlobalIndexation ? Particles.GetConstArrayView(AnimationPositions) : TConstArrayView<FSolverVec3>(AnimationPositions);
	const TConstArrayView<FSolverVec3> AnimationNormalsView = bMeshUseGlobalIndexation ? Particles.GetConstArrayView(AnimationNormals) : TConstArrayView<FSolverVec3>(AnimationNormals);
#if INTEL_ISPC
	if (SphereRadii.Num() == ParticleCount)
	{
		if (SphereOffsetDistances.Num() == ParticleCount)
		{
			ispc::ApplySphericalBackstopConstraintsWithMaps(
				(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
				(const ispc::FVector3f*)AnimationPositionsView.GetData(),
				(const ispc::FVector3f*)AnimationNormalsView.GetData(),
				SphereOffsetDistances.GetData(),
				SphereRadii.GetData(),
				BackstopDistanceBase * GetScale(),
				BackstopDistanceRange * GetScale(),
				BackstopRadiusBase * GetScale(),
				BackstopRadiusRange * GetScale(),
				0,
				ParticleCount);
		}
		else
		{
			ispc::ApplySphericalBackstopConstraintsWithRadiusMap(
				(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
				(const ispc::FVector3f*)AnimationPositionsView.GetData(),
				(const ispc::FVector3f*)AnimationNormalsView.GetData(),
				SphereRadii.GetData(),
				BackstopDistanceBase * GetScale(),
				BackstopRadiusBase * GetScale(),
				BackstopRadiusRange * GetScale(),
				0,
				ParticleCount);
		}
	}
	else if (SphereOffsetDistances.Num() == ParticleCount)
	{
		ispc::ApplySphericalBackstopConstraintsWithDistanceMap(
			(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
			(const ispc::FVector3f*)AnimationPositionsView.GetData(),
			(const ispc::FVector3f*)AnimationNormalsView.GetData(),
			SphereOffsetDistances.GetData(),
			BackstopDistanceBase * GetScale(),
			BackstopDistanceRange * GetScale(),
			BackstopRadiusBase * GetScale(),
			0,
			ParticleCount);
	}
	else
	{
		ispc::ApplySphericalBackstopConstraintsWithoutMaps(
			(ispc::FVector4f*)Particles.GetPAndInvM().GetData(),
			(const ispc::FVector3f*)AnimationPositionsView.GetData(),
			(const ispc::FVector3f*)AnimationNormalsView.GetData(),
			BackstopDistanceBase * GetScale(),
			BackstopRadiusBase * GetScale(),
			0,
			ParticleCount);
	}
#endif
}

#if CHAOS_DEBUG_DRAW
void FPBDSphericalBackstopConstraint::DebugDrawDistances(
	const TConstArrayView<FSolverVec3>& InAnimationPositions,
	const TConstArrayView<FSolverVec3>& InAnimationNormals,
	const Chaos::FDebugDrawHandle& Handle,
	const FDeformableDebugDrawParams& Params) const
{
	Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
	const FSolverReal LocalSpaceScale = (FSolverReal)Params.LocalSpaceScale;
	Draw.SetColor(DeformableDebugDraw::DynamicColor);
	for (int32 Index = 0; Index < InAnimationPositions.Num(); ++Index)
	{
		if (!DeformableDebugDrawFilter::ShouldDrawParticle(Params.Filter, Index))
		{
			continue;
		}
		const FSolverReal BackstopDist = GetBackstopDistance(Index) * Scale * LocalSpaceScale;
		const FSolverReal BackstopRad = GetBackstopRadius(Index) * Scale * LocalSpaceScale;
		const FVector AnimNormal(InAnimationNormals[Index]);
		const FVector Pos0 = DeformableDebugDraw::GetWorldPosition(Params, FVector(InAnimationPositions[Index]));
		const FVector Pos1 = Pos0 - (bUseLegacyBackstop ? BackstopDist - BackstopRad : BackstopDist) * AnimNormal;
		Draw.DrawLine(Pos0, Pos1);
	}
}

void FPBDSphericalBackstopConstraint::DebugDrawBackstops(
	const TConstArrayView<FSolverVec3>& InAnimationPositions,
	const TConstArrayView<FSolverVec3>& InAnimationNormals,
	const TConstArrayView<FSolverVec3>& InParticlePositions,
	const Chaos::FDebugDrawHandle& Handle,
	const FDeformableDebugDrawParams& Params) const
{
	Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
	const FSolverReal LocalSpaceScale = (FSolverReal)Params.LocalSpaceScale;
	uint8 ColorSeed = 0;
	for (int32 Index = 0; Index < InAnimationPositions.Num(); ++Index)
	{
		if (!DeformableDebugDrawFilter::ShouldDrawParticle(Params.Filter, Index))
		{
			ColorSeed += 157;  // Keep color rotation consistent
			continue;
		}
		ColorSeed += 157;
		const FLinearColor ColorLight = FLinearColor::MakeFromHSV8(ColorSeed, 160, 128);
		const FLinearColor ColorDark = FLinearColor::MakeFromHSV8(ColorSeed, 160, 64);

		const FSolverReal BackstopRad = GetBackstopRadius(Index) * Scale * LocalSpaceScale;
		const FSolverReal BackstopDist = GetBackstopDistance(Index) * Scale * LocalSpaceScale;
		const FVector AnimNormal(InAnimationNormals[Index]);
		const FVector Pos0 = DeformableDebugDraw::GetWorldPosition(Params, FVector(InAnimationPositions[Index]));
		const FVector Pos1 = Pos0 - (bUseLegacyBackstop ? BackstopDist - BackstopRad : BackstopDist) * AnimNormal;
		const FVector Pos2 = DeformableDebugDraw::GetWorldPosition(Params, FVector(InParticlePositions[Index]));

		// Draw line from backstop boundary to particle
		Draw.SetColor(ColorLight);
		Draw.DrawLine(Pos1, Pos2);

		// Draw arcs approximating the backstop sphere
		if (BackstopRad > 0.)
		{
			Draw.SetColor(ColorDark);
			const FVector Center = Pos0 - (bUseLegacyBackstop ? BackstopDist : BackstopRad + BackstopDist) * AnimNormal;
			constexpr FSolverReal ArcLength = (FSolverReal)5.;
			const FSolverReal ArcAngle = (FSolverReal)360. * ArcLength / FMath::Max(BackstopRad * (FSolverReal)2. * UE_PI, ArcLength);

			auto DrawBackstopArc = [&](const FVector& Axis)
			{
				constexpr FSolverReal MaxCosAngle = (FSolverReal)0.99;
				if (FMath::Abs(FVector::DotProduct(AnimNormal, Axis)) < MaxCosAngle)
				{
					const FVector ArcAxis0 = FVector::CrossProduct(Axis, AnimNormal).GetSafeNormal();
					DeformableDebugDraw::DrawWireArc(Handle, Center, AnimNormal, ArcAxis0, -ArcAngle / 2., ArcAngle / 2., BackstopRad);
				}
			};
			DrawBackstopArc(FVector::ForwardVector);
			DrawBackstopArc(FVector::UpVector);
			DrawBackstopArc(FVector::RightVector);
		}
	}
}
#endif // CHAOS_DEBUG_DRAW

}  // End namespace Chaos::Softs
