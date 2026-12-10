// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionSimplifyUtils.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/MeshTangents.h"
#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"
#include "MeshConstraintsUtil.h"
#include "MeshPartitionEditorModule.h"
#include "MeshQueries.h"
#include "MeshSimplification.h"
#include "MeshSimplificationQuadrics.h"
#include "ProjectionTargets.h"

namespace UE::MeshPartition
{

namespace SimplifyUtilsLocals
{
	using FAttributeAwareSimplification = Geometry::TMeshSimplification<Geometry::FAttrBasedQuadricErrorV2d>;

	// struct to organize additional QEM simplifier configuration that is not currently exposed to the user
	struct FQEMSimplifyMeshOptions
	{
		const bool bAllowSeamCollapse = true;
		const bool bAllowSeamSmoothing = true;
		const bool bAllowSeamSplits = true;
		const bool bPreserveVertexPositions = false;
		const bool bRetainQuadricMemory = false;
		const bool bAutoCompact = true;
		const bool bUseTriangleQuadric = false;
	};
}

void SimplifyDynamicMesh(
	UE::Geometry::FDynamicMesh3& EditMesh,
	const FMeshPartitionSimplifyCoreParams& SimplifySettings,
	bool bShouldRecomputeNormals,
	bool bShouldRecomputeTangents,
	bool bFullyConstrainOpenBoundary,
	const TSet<int32>* InFullyConstrainedVerts,
	const UE::Geometry::FDynamicMeshWeightAttribute* InDensityWeightLayer,
	float InRelativeDensity,
	FSimplifyMeasuredDeviation* OutMeasuredDeviation)
{
	using namespace UE::Geometry;
	using namespace SimplifyUtilsLocals;

	const bool bUsingGeometricTolerance = SimplifySettings.ErrorTolerance > 0.f;
	const bool bUsingEdgeLength = SimplifySettings.EdgeLength > 0.f;
	const bool bUsingMaxTrianglesCap = SimplifySettings.MaxTrianglesFraction < 1.f;

	if (!bUsingEdgeLength && !bUsingGeometricTolerance && !bUsingMaxTrianglesCap)
	{
		// no simplification requested
		UE_LOGF(LogMegaMeshEditor, Warning, "MeshPartition simplify: not applying mesh reduction. EdgeLength, ErrorTolerance, or MaxTrianglesFraction<1 must be set.");
		return;
	}

	FQEMSimplifyMeshOptions QEMOptions;

	// undo splitting done by uv layout
	FMergeCoincidentMeshEdges Welder(&EditMesh);
	Welder.Apply();

	// Refresh the per-corner normal overlay when the caller asked for fresh normals - this is what
	// the FAttrBasedQuadricErrorV2d quadric reads, and what flows out to the MeshDescription.
	// No-op when the mesh has no normal overlay.
	if (bShouldRecomputeNormals)
	{
		FMeshNormals::QuickRecomputeOverlayNormals(EditMesh);
	}

	if (bShouldRecomputeTangents)
	{
		FMeshTangentsf::ComputeDefaultOverlayTangents(EditMesh);
	}

	using SimplificationType = FAttributeAwareSimplification;

	// Standard simplifier setup
	FAttributeAwareSimplification Simplifier(&EditMesh);

	// PlaneQuadric corresponds to what classic QEM does
	Simplifier.QuadricOptions.QuadricVariant =
		QEMOptions.bUseTriangleQuadric ?
		Geometry::FAttrBasedQuadricErrorV2d::EQuadricVariant::TriangleQuadric :
		Geometry::FAttrBasedQuadricErrorV2d::EQuadricVariant::PlaneQuadric;

	Simplifier.QuadricOptions.NormalAttributeWeight   = SimplifySettings.NormalAttributeWeight;
	Simplifier.QuadricOptions.TangentAttributeWeight  = SimplifySettings.TangentAttributeWeight;
	Simplifier.QuadricOptions.ColorAttributeWeight    = SimplifySettings.ColorAttributeWeight;
	Simplifier.QuadricOptions.TexCoordAttributeWeight = SimplifySettings.TexCoordAttributeWeight;
	Simplifier.QuadricOptions.WeightLayerWeight       = SimplifySettings.WeightLayerWeight;

	// setting this to X will make the simplifier aware that the scale of the object is X times larger
	// than that for which the attribute weights were chosen.
	//
	Simplifier.QuadricOptions.ScaleCorrection = SimplifySettings.ScaleCorrection;

	if (QEMOptions.bUseTriangleQuadric)
	{
		// on triangle quadrics, the sigma has a different meaning and scaling (vertex variance).
		Simplifier.RegularizeWeight = SimplifySettings.MeshRegularization;
	}
	else
	{
		Simplifier.QuadricOptions.SigmaN = SimplifySettings.MeshRegularization;
	}

	// projection mesh only used to calculate distances for termination
	Simplifier.ProjectionMode = FAttributeAwareSimplification::ETargetProjectionMode::NoProjection;

	// Pre-simplification copy is needed for the ErrorTolerance projection target and for
	// post-pass deviation measurement; skip it when neither is requested.
	const bool bNeedProjectionMesh = bUsingGeometricTolerance || OutMeasuredDeviation != nullptr;
	TUniquePtr<FDynamicMesh3> ProjectionMesh;
	TUniquePtr<FDynamicMeshAABBTree3> Spatial;
	FMeshProjectionTarget ProjectionTarget;
	if (bNeedProjectionMesh)
	{
		ProjectionMesh = MakeUnique<FDynamicMesh3>(EditMesh);
		Spatial = MakeUnique<FDynamicMeshAABBTree3>(ProjectionMesh.Get(), true);
	}
	if (bUsingGeometricTolerance)
	{
		ProjectionTarget.Mesh = ProjectionMesh.Get();
		ProjectionTarget.Spatial = Spatial.Get();
		Simplifier.SetProjectionTarget(&ProjectionTarget);
	}

	Simplifier.DEBUG_CHECK_LEVEL = 0;
	Simplifier.bRetainQuadricMemory = QEMOptions.bRetainQuadricMemory;
	Simplifier.bAllowSeamCollapse = QEMOptions.bAllowSeamCollapse;

	if (QEMOptions.bAllowSeamCollapse)
	{
		Simplifier.SetEdgeFlipTolerance(1.e-5);
		if (EditMesh.HasAttributes())
		{
			EditMesh.Attributes()->SplitAllBowties();	// eliminate any bowties that might have formed on attribute seams.
		}
	}

	const EEdgeRefineFlags MeshBoundaryConstraints   = bFullyConstrainOpenBoundary
		? EEdgeRefineFlags::FullyConstrained
		: (EEdgeRefineFlags)((int)EEdgeRefineFlags::CollapseOnly | (int)EEdgeRefineFlags::NoTopologyMerge);
	const EEdgeRefineFlags GroupBorderConstraints    = EEdgeRefineFlags::NoConstraint;
	const EEdgeRefineFlags MaterialBorderConstraints = (EEdgeRefineFlags)((int)EEdgeRefineFlags::CollapseOnly | (int)EEdgeRefineFlags::NoTopologyMerge);

	FMeshConstraints Constraints;
	FMeshConstraintsUtil::ConstrainAllBoundariesAndSeams(Constraints, EditMesh,
		MeshBoundaryConstraints, GroupBorderConstraints, MaterialBorderConstraints,
		QEMOptions.bAllowSeamSplits, QEMOptions.bAllowSeamSmoothing, QEMOptions.bAllowSeamCollapse);

	if (!bFullyConstrainOpenBoundary)
	{
		// If not fully constraining boundary, still try to keep its shape
		constexpr double MeshBoundaryCornerAngleThresholdDegrees = 45.;
		FMeshConstraintsUtil::SetBoundaryConstraintsWithProjection(Constraints, FMeshConstraintsUtil::EBoundaryType::Mesh, EditMesh, MeshBoundaryCornerAngleThresholdDegrees);
	}

	// Apply caller-supplied vertex overrides last so they win over the boundary/seam defaults.
	if (InFullyConstrainedVerts != nullptr)
	{
		const FVertexConstraint FullyConstrained = FVertexConstraint::FullyConstrained();
		for (int32 VID : *InFullyConstrainedVerts)
		{
			if (EditMesh.IsVertex(VID))
			{
				Constraints.SetOrUpdateVertexConstraint(VID, FullyConstrained);
			}
		}
	}

	// Count triangles that could be removed by a collapse - at least one vert must be deletable.
	// The Min/MaxTrianglesFraction targets are taken against this count rather than the full
	// triangle count so the fractions reflect the user-controllable portion of the mesh.
	int32 EligibleTriCount = 0;
	for (int32 Tid : EditMesh.TriangleIndicesItr())
	{
		const FIndex3i Tri = EditMesh.GetTriangle(Tid);
		if (!Constraints.GetVertexConstraint(Tri.A).bCannotDelete
			|| !Constraints.GetVertexConstraint(Tri.B).bCannotDelete
			|| !Constraints.GetVertexConstraint(Tri.C).bCannotDelete)
		{
			++EligibleTriCount;
		}
	}
	const int32 ConstrainedTriCount = EditMesh.TriangleCount() - EligibleTriCount;

	Simplifier.SetExternalConstraints(MoveTemp(Constraints));

	if (QEMOptions.bPreserveVertexPositions)
	{
		Simplifier.CollapseMode = SimplificationType::ESimplificationCollapseModes::MinimalExistingVertexError;
	}

	const float MinTrianglesFraction = FMath::Clamp(SimplifySettings.MinTrianglesFraction, 0.f, 1.f);
	float MaxTrianglesFraction = FMath::Clamp(SimplifySettings.MaxTrianglesFraction, 0.f, 1.f);
	if (MaxTrianglesFraction < MinTrianglesFraction)
	{
		UE_LOGF(LogMegaMeshEditor, Warning, "Simplification MaxTrianglesFraction (%.3f) is less than MinTrianglesFraction (%.3f); using MinTrianglesFraction as the upper bound.", MaxTrianglesFraction, MinTrianglesFraction);
		MaxTrianglesFraction = MinTrianglesFraction;
	}

	if (bUsingGeometricTolerance)
	{
		Simplifier.GeometricErrorConstraint = SimplificationType::EGeometricErrorCriteria::PredictedPointToProjectionTarget;
		Simplifier.GeometricErrorTolerance = SimplifySettings.ErrorTolerance;

		// MaxTrianglesFraction enforces an upper bound on the result triangle count regardless of
		// error tolerance: while the mesh is still above this count, collapses are allowed even
		// when they would normally exceed the tolerance.
		if (MaxTrianglesFraction < 1.f)
		{
			Simplifier.MaxResultTriangleCount = ConstrainedTriCount + FMath::CeilToInt(EligibleTriCount * MaxTrianglesFraction);
		}
	}

	// Density bias for the per-edge target/error scales used by the active termination
	// criterion. Positive RelativeDensity preserves detail in high-weight regions.
	if (InDensityWeightLayer != nullptr && InRelativeDensity != 0.f)
	{
		const double RelDensity = InRelativeDensity;
		const FDynamicMeshWeightAttribute* WeightLayer = InDensityWeightLayer;

		// Per-edge scales: pick the endpoint weight that backs off near the boundary between
		// high- and low-weight regions (min for positive density, max for negative).
		auto EdgeEndpointScale = [WeightLayer, RelDensity](const FDynamicMesh3& Mesh, int VertexA, int VertexB) -> double
		{
			float WeightA = 0.f, WeightB = 0.f;
			WeightLayer->GetValue(VertexA, &WeightA);
			WeightLayer->GetValue(VertexB, &WeightB);
			const double WA = FMath::Clamp<double>(WeightA, 0.0, 1.0);
			const double WB = FMath::Clamp<double>(WeightB, 0.0, 1.0);
			const double UseWeight = RelDensity < 0.0 ? FMath::Max(WA, WB) : FMath::Min(WA, WB);
			return FMath::Pow(0.5, -RelDensity * UseWeight);
		};

		if (bUsingEdgeLength)
		{
			Simplifier.CustomEdgeLengthScaleF = EdgeEndpointScale;
		}
		if (bUsingGeometricTolerance)
		{
			Simplifier.CustomGeometricErrorScaleF = EdgeEndpointScale;
		}
		// TODO: Could also scale Simplifier.CustomQuadricErrorScaleF, but it's difficult to tune -- 
		// sensitive to the overall simplifier scale and regularization params and can cause bad results if values go out of a reasonable range
	}

	if (bUsingEdgeLength)
	{
		Simplifier.SimplifyToEdgeLength(SimplifySettings.EdgeLength);
	}
	else if (bUsingGeometricTolerance)
	{
		// MinTrianglesFraction is the floor when ErrorTolerance drives termination; the geometric
		// constraint stops collapses earlier when the tolerance is reached.
		const int TargetTri = ConstrainedTriCount + FMath::FloorToInt(EligibleTriCount * MinTrianglesFraction);
		Simplifier.SimplifyToTriangleCount(FMath::Max(TargetTri, 1));
	}
	else
	{
		// Pure triangle-count target driven by MaxTrianglesFraction (ErrorTolerance == 0).
		const int TargetTri = ConstrainedTriCount + FMath::FloorToInt(EligibleTriCount * MaxTrianglesFraction);
		Simplifier.SimplifyToTriangleCount(FMath::Max(1, TargetTri));
	}

	// Measure the actual deviation against the retained original surface as a symmetric
	// Hausdorff distance (max of the two one-sided maxima). With ErrorTolerance the achieved
	// value can exceed the authored tolerance (MaxTrianglesFraction may force extra collapses
	// past it), so this is the value callers should use to drive auto ScreenSize, not the
	// authored ErrorTolerance.
	if (OutMeasuredDeviation != nullptr && ProjectionMesh.IsValid() && Spatial.IsValid())
	{
		double MinDistance = 0.0;
		double AvgDistance = 0.0;
		double RMSDeviation = 0.0;

		// Forward pass: simplified vertices -> original surface.
		TMeshQueries<FDynamicMesh3>::MeshDistanceStatistics(
			EditMesh, *Spatial,
			(const FDynamicMesh3*)nullptr,
			(const FDynamicMeshAABBTree3*)nullptr,
			/*bSymmetric*/ false,
			OutMeasuredDeviation->OneSidedMaxDeviation, MinDistance, AvgDistance, RMSDeviation);

		// Reverse pass: original vertices -> simplified surface. Needs a fresh AABB tree
		// on the post-simplification mesh.
		FDynamicMeshAABBTree3 EditMeshSpatial(&EditMesh, true);
		double ReverseMaxDistance = 0.0;
		TMeshQueries<FDynamicMesh3>::MeshDistanceStatistics(
			*ProjectionMesh, EditMeshSpatial,
			(const FDynamicMesh3*)nullptr,
			(const FDynamicMeshAABBTree3*)nullptr,
			/*bSymmetric*/ false,
			ReverseMaxDistance, MinDistance, AvgDistance, RMSDeviation);

		OutMeasuredDeviation->SymmetricMaxDeviation = FMath::Max(OutMeasuredDeviation->OneSidedMaxDeviation, ReverseMaxDistance);
	}
}

} // namespace UE::MeshPartition
