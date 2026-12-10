// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionSimplifyOp.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

namespace UE::MeshPartition
{

FMegaMeshSimplifyBackgroundOp::FMegaMeshSimplifyBackgroundOp(const FName& InOperationName)
	: MeshPartition::IModifierBackgroundOp(InOperationName)
{
}

void FMegaMeshSimplifyBackgroundOp::GetInstancesInBounds(const FBox& InBounds, TArray<FInstanceInfo>& OutInstanceInfos) const
{
	FInstanceInfo Desc;
	Desc.InstanceID = 0;
	Desc.Bounds = GlobalBounds;
	Desc.ReadViewComponents = EMeshViewComponents::DynamicSubmesh;
	Desc.WriteViewComponents = EMeshViewComponents::DynamicSubmesh;

	if (Desc.Bounds.Intersect(InBounds))
	{
		OutInstanceInfos.Add(Desc);
	}
}

void FMegaMeshSimplifyBackgroundOp::ApplyModifications(MeshPartition::FMeshView& InMeshView, const FTransform3d& MegaMeshTransform, const FInstanceInfo& InInstanceDesc) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MeshPartition::USimplifyModifier::ApplyModifications);

	using namespace Geometry;

	FDynamicMesh3& Submesh = InMeshView.GetSubmeshMutable();

	const FDynamicMeshWeightAttribute* DensityWeightLayer = nullptr;
	if (bUseDensityWeightChannel)
	{
		if (const FDynamicMeshAttributeSet* const Attribs = Submesh.Attributes())
		{
			for (int32 Idx = 0; Idx < Attribs->NumWeightLayers(); ++Idx)
			{
				if (Attribs->GetWeightLayer(Idx)->GetName() == DensityWeightChannelName)
				{
					DensityWeightLayer = Attribs->GetWeightLayer(Idx);
				}
			}
		}
	}

	auto IsVertInCoverage = [this, &Submesh, &MegaMeshTransform](int32 Vid)
	{
		const FVector3d LocalPosition = ModifierToWorld.InverseTransformPosition(
			MegaMeshTransform.TransformPosition(Submesh.GetVertex(Vid)));
		return LocalCoverage.Contains(LocalPosition);
	};

	auto VertAtBelowThreshold = [this, DensityWeightLayer](int32 Vid)
	{
		float Value = 0.f;
		DensityWeightLayer->GetValue(Vid, &Value);
		return Value <= MinWeightThreshold;
	};

	// Lock every vert outside the ROI
	TSet<int32> LockedVerts;
	int32 NumEligible = 0;
	for (int32 Vid : Submesh.VertexIndicesItr())
	{
		const bool bEligible = IsVertInCoverage(Vid)
			&& (!bUseWeightThreshold || !DensityWeightLayer || !VertAtBelowThreshold(Vid));
		if (bEligible)
		{
			++NumEligible;
		}
		else
		{
			LockedVerts.Add(Vid);
		}
	}

	if (NumEligible == 0)
	{
		return;
	}

	MeshPartition::SimplifyDynamicMesh(
		Submesh,
		CoreParams,
		/*bShouldRecomputeNormals*/ false,
		/*bShouldRecomputeTangents*/ false,
		/*bFullyConstrainOpenBoundary*/ true,
		&LockedVerts,
		DensityWeightLayer,
		RelativeDensity);
}

} // namespace UE::MeshPartition
