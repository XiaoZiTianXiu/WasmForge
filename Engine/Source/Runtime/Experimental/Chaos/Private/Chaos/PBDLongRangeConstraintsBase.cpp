// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/PBDLongRangeConstraintsBase.h"
#include "Chaos/Deformable/DeformableDebugDraw.h"

#if CHAOS_DEBUG_DRAW
#include "Chaos/ChaosDebugDrawInterface.h"
#endif

#include "Chaos/Map.h"
#include "Chaos/Vector.h"
#include "Chaos/Framework/Parallel.h"
#include "ChaosStats.h"
#include "HAL/IConsoleManager.h"

DECLARE_CYCLE_STAT(TEXT("Chaos Cloth Compute Geodesic Constraints"), STAT_ChaosClothComputeGeodesicConstraints, STATGROUP_Chaos);

int32 ChaosPBDLongRangeConstraintsMinParallelBatchSize = 500;

FAutoConsoleVariableRef CVarChaosPBDLongRangeConstraintsMinParallelBatchSize(
	TEXT("p.Chaos.PBDLongRangeConstraints.MinParallelBatchSize"),
	ChaosPBDLongRangeConstraintsMinParallelBatchSize,
	TEXT("The minimum number of long range tethers in a batch to process in parallel."),
	ECVF_Cheat);

namespace Chaos::Softs {

int32 FPBDLongRangeConstraintsBase::GetMinParallelBatchSize()
{
	return ChaosPBDLongRangeConstraintsMinParallelBatchSize;
}

FPBDLongRangeConstraintsBase::FPBDLongRangeConstraintsBase(
	const FSolverParticlesRange& Particles,
	const TArray<TConstArrayView<TTuple<int32, int32, FRealSingle>>>& InTethers,
	const TConstArrayView<FRealSingle>& StiffnessMultipliers,
	const TConstArrayView<FRealSingle>& ScaleMultipliers,
	const FSolverVec2& InStiffness,
	const FSolverVec2& InScale,
	FSolverReal MaxStiffness,
	FSolverReal MeshScale)
	: Tethers(InTethers)
	, ParticleOffset(0)
	, ParticleCount(Particles.GetRangeSize())
	, Stiffness(
		InStiffness,
		StiffnessMultipliers,
		ParticleCount,
		FPBDStiffness::DefaultTableSize,
		FPBDStiffness::DefaultParameterFitBase,
		MaxStiffness)
	, TetherScale(
		InScale.ClampAxes(MinTetherScale, MaxTetherScale)* MeshScale,
		ScaleMultipliers,
		ParticleCount)
{
	// Apply default properties
	ApplyProperties((FSolverReal)(1. / FPBDStiffness::ParameterFrequency), 1);
}

FPBDLongRangeConstraintsBase::FPBDLongRangeConstraintsBase(
	const FSolverParticles& Particles,
	const int32 InParticleOffset,
	const int32 InParticleCount,
	const TArray<TConstArrayView<TTuple<int32, int32, FRealSingle>>>& InTethers,
	const TConstArrayView<FRealSingle>& StiffnessMultipliers,
	const TConstArrayView<FRealSingle>& ScaleMultipliers,
	const FSolverVec2& InStiffness,
	const FSolverVec2& InScale,
	FSolverReal MaxStiffness,
	FSolverReal MeshScale)
	: Tethers(InTethers)
	, ParticleOffset(InParticleOffset)
	, ParticleCount(InParticleCount)
	, Stiffness(
		InStiffness,
		StiffnessMultipliers,
		InParticleCount,
		FPBDStiffness::DefaultTableSize,
		FPBDStiffness::DefaultParameterFitBase,
		MaxStiffness)
	, TetherScale(
		InScale.ClampAxes(MinTetherScale, MaxTetherScale) * MeshScale,
		ScaleMultipliers,
		InParticleCount)
{
	// Apply default properties
	ApplyProperties((FSolverReal)(1. / FPBDStiffness::ParameterFrequency), 1);
}

#if CHAOS_DEBUG_DRAW
void FPBDLongRangeConstraintsBase::DebugDraw(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const
{
	Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
	auto PseudoRandomColor = [](int32 NumColorRotations) -> FLinearColor
	{
		constexpr uint8 Spread = 157;
		uint8 Seed = Spread;
		for (int32 Rotation = 0; Rotation < NumColorRotations; ++Rotation)
		{
			Seed += Spread;
		}
		return FLinearColor::MakeFromHSV8(Seed, 160, 128);
	};

	for (int32 BatchIndex = 0; BatchIndex < Tethers.Num(); ++BatchIndex)
	{
		const FLinearColor Color = PseudoRandomColor(BatchIndex);
		Draw.SetColor(Color);

		const TConstArrayView<FTether>& TetherBatch = Tethers[BatchIndex];
		for (const FTether& Tether : TetherBatch)
		{
			if (!DeformableDebugDrawFilter::ShouldDrawEdge(Params.Filter, GetStartIndex(Tether), GetEndIndex(Tether)))
			{
				continue;
			}
			const FVector KinematicPos = DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.X(GetStartIndex(Tether))));
			const FVector DynamicPos = DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.X(GetEndIndex(Tether))));
			Draw.DrawLine(KinematicPos, DynamicPos);
			Draw.DrawPoint(DynamicPos);
		}
	}
}
#endif // CHAOS_DEBUG_DRAW

}  // End namespace Chaos::Softs

