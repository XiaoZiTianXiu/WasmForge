// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PBDExtremeDeformationConstraints.h"
#include "Chaos/Deformable/DeformableDebugDraw.h"

#if CHAOS_DEBUG_DRAW
#include "Chaos/ChaosDebugDrawInterface.h"
#endif

#include "HAL/IConsoleManager.h"

namespace Chaos::Softs
{

namespace Private
{
	bool bOverrideExtremeDeformationEdgeRatioThreshold = false;
	FAutoConsoleVariableRef CVarOverrideExtremeDeformationEdgeRatioThreshold(TEXT("p.ExtremeDeformationConstraints.OverrideExtremeDeformationEdgeRatioThreshold"), bOverrideExtremeDeformationEdgeRatioThreshold, TEXT("Override asset-based extreme deformation edge ratio threshold with GlobalExtremeDeformationEdgeRatioThreshold."));
	float GlobalExtremeDeformationEdgeRatioThreshold = FLT_MAX;
	FAutoConsoleVariableRef CVarGlobalExtremeDeformationEdgeRatioThreshold(TEXT("p.ExtremeDeformationConstraints.GlobalExtremeDeformationEdgeRatioThreshold"), GlobalExtremeDeformationEdgeRatioThreshold, TEXT("Global extreme deformation edge ratio threshold parameter to trigger position reset."));
}

FSolverReal FPBDExtremeDeformationConstraints::GetThreshold() const
{
	if (Private::bOverrideExtremeDeformationEdgeRatioThreshold)
	{
		return Private::GlobalExtremeDeformationEdgeRatioThreshold;
	}
	return ExtremeDeformationThreshold;
}

bool FPBDExtremeDeformationConstraints::IsExtremelyDeformed(TConstArrayView<Softs::FSolverVec3> Positions) const
{
	const FSolverReal Threshold = GetThreshold();
	for (int32 ConstraintIndex = 0; ConstraintIndex < Constraints.Num(); ++ConstraintIndex)
	{
		const auto& Constraint = Constraints[ConstraintIndex];
		const int32 i1 = Constraint[0];
		const int32 i2 = Constraint[1];
		const FSolverVec3& P1 = Positions[i1];
		const FSolverVec3& P2 = Positions[i2];
		const FSolverReal EdgeLengthRatio = (P1 - P2).Size() / Dists[ConstraintIndex];
		if (EdgeLengthRatio > Threshold)
		{
			return true;
		}
	}
	return false;
}

bool FPBDExtremeDeformationConstraints::IsExtremelyDeformed(TConstArrayView<Softs::FSolverVec3> Positions, const Softs::FSolverVec3* const RefencePositions) const
{
	const FSolverReal Threshold = GetThreshold();
	for (int32 ConstraintIndex = 0; ConstraintIndex < Constraints.Num(); ++ConstraintIndex)
	{
		const auto& Constraint = Constraints[ConstraintIndex];
		const int32 i1 = Constraint[0];
		const int32 i2 = Constraint[1];
		const FSolverVec3& P1 = Positions[i1];
		const FSolverVec3& P2 = Positions[i2];
		const FSolverVec3& RefP1 = RefencePositions[i1];
		const FSolverVec3& RefP2 = RefencePositions[i2];
		const FSolverReal EdgeLengthRatio = (P1 - P2).Size() / (RefP1 - RefP2).Size();
		if (EdgeLengthRatio > Threshold)
		{
			return true;
		}
	}
	return false;
}

TArray<TVec2<int32>> FPBDExtremeDeformationConstraints::GetExtremelyDeformedEdges(TConstArrayView<Softs::FSolverVec3> Positions) const
{
	const FSolverReal Threshold = GetThreshold();
	TArray<TVec2<int32>> OutEdges;
	for (int32 ConstraintIndex = 0; ConstraintIndex < Constraints.Num(); ++ConstraintIndex)
	{
		const TVec2<int32>& Constraint = Constraints[ConstraintIndex];
		const int32 i1 = Constraint[0];
		const int32 i2 = Constraint[1];
		const FSolverVec3& P1 = Positions[i1];
		const FSolverVec3& P2 = Positions[i2];
		const FSolverReal EdgeLengthRatio = (P1 - P2).Size() / Dists[ConstraintIndex];
		if (EdgeLengthRatio > Threshold)
		{
			OutEdges.Add(Constraint);
		}
	}
	return OutEdges;
}

TArray<TVec2<int32>> FPBDExtremeDeformationConstraints::GetExtremelyDeformedEdges(TConstArrayView<Softs::FSolverVec3> Positions, const Softs::FSolverVec3* const RefencePositions) const
{
	const FSolverReal Threshold = GetThreshold();
	TArray<TVec2<int32>> OutEdges;
	for (int32 ConstraintIndex = 0; ConstraintIndex < Constraints.Num(); ++ConstraintIndex)
	{
		const TVec2<int32>& Constraint = Constraints[ConstraintIndex];
		const int32 i1 = Constraint[0];
		const int32 i2 = Constraint[1];
		const FSolverVec3& P1 = Positions[i1];
		const FSolverVec3& P2 = Positions[i2];
		const FSolverVec3& RefP1 = RefencePositions[i1];
		const FSolverVec3& RefP2 = RefencePositions[i2];
		const FSolverReal EdgeLengthRatio = (P1 - P2).Size() / (RefP1 - RefP2).Size();
		if (EdgeLengthRatio > Threshold)
		{
			OutEdges.Add(Constraint);
		}
	}
	return OutEdges;
}

#if CHAOS_DEBUG_DRAW
void FPBDExtremeDeformationConstraints::DebugDraw(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const
{
	Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
	static const FLinearColor DynamicColor = FColor::Red;
	static const FLinearColor KinematicColor = FColor::Purple;

	const TArray<TVec2<int32>> DeformedEdges = GetExtremelyDeformedEdges(Particles.XArray());
	for (int32 EdgeIndex = 0; EdgeIndex < DeformedEdges.Num(); ++EdgeIndex)
	{
		const TVec2<int32>& Edge = DeformedEdges[EdgeIndex];
		if (!DeformableDebugDrawFilter::ShouldDrawEdge(Params.Filter, Edge[0], Edge[1]))
		{
			continue;
		}
		const bool bIsKinematic = (Particles.InvM(Edge[0]) == (FSolverReal)0.) && (Particles.InvM(Edge[1]) == (FSolverReal)0.);
		Draw.SetColor(bIsKinematic ? KinematicColor : DynamicColor);
		Draw.DrawLine(DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.X(Edge[0]))), DeformableDebugDraw::GetWorldPosition(Params, FVector(Particles.X(Edge[1]))));
	}
}
#endif // CHAOS_DEBUG_DRAW

} // End namespace Chaos::Softs
