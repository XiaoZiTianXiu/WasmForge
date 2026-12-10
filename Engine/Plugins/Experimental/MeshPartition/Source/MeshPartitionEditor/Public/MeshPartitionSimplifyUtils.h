// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DynamicMesh/DynamicMeshAttributeSet.h" // FDynamicMeshWeightAttribute

#include "MeshPartitionSimplifyUtils.generated.h"

#define UE_API MESHPARTITIONEDITOR_API

namespace UE::Geometry { class FDynamicMesh3; }

/**
 * Core inputs to the attribute-aware QEM simplifier shared between the MeshPartition
 * static-mesh-transformer LOD path and the Simplify modifier
 */
USTRUCT()
struct FMeshPartitionSimplifyCoreParams
{
	GENERATED_BODY()

	/**
	 * If positive, acceptable geometric deviation from the input surface, otherwise unused.
	 * Will not decimate further than MinTrianglesFraction, and will always decimate at
	 * least to MaxTrianglesFraction (regardless of error tolerance). This is the recommended
	 * way of controlling detail.
	 */
	UPROPERTY(EditAnywhere, Category = "Simplification")
	float ErrorTolerance = 0.f;

	/** If positive, maximum edge length to simplify up to. */
	UPROPERTY(EditAnywhere, Category = "Simplification")
	float EdgeLength = 0.f;

	/**
	 * Keep at least this fraction of the simplification-eligible triangles (those with at least one
	 * deletable vertex). Only applies when using error tolerance criterion.
	 */
	UPROPERTY(EditAnywhere, Category = "Simplification", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float MinTrianglesFraction = 0.01f;

	/**
	 * Maximum fraction of the simplification-eligible triangles (those with at least one deletable
	 * vertex) to retain. When ErrorTolerance > 0, this is a cap: the simplifier will always decimate
	 * at least to this fraction, even if the error tolerance would otherwise prevent further collapses.
	 * When ErrorTolerance == 0, this is the target retention fraction. Default 1 = no reduction from
	 * this criterion.
	 */
	UPROPERTY(EditAnywhere, Category = "Simplification", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float MaxTrianglesFraction = 1.0f;

	/**
	 * Scaling term to re-balance the geometric and attribute layer influence of the simplifier.
	 * This value should reflect the relative scale of feature size of terrain vs standard assets.
	 * Increasing this value boosts the preservation of attributes (normals, tangents, UVs), but
	 * increasing it excessively will degrade geometric fidelity.
	 */
	UPROPERTY(EditAnywhere, Category = "Simplification")
	float ScaleCorrection = 100.0f;

	/** Regularization weight that can help to produce higher intrinsic quality in flat areas. */
	UPROPERTY(EditAnywhere, Category = "Simplification")
	float MeshRegularization = 0.0005f;

	/**
	 * Influence of per-corner normals on the attribute-aware quadric. Larger values preserve normal
	 * fidelity at the expense of geometry; 0 disables the normal term entirely.
	 */
	UPROPERTY(EditAnywhere, Category = "Simplification|Advanced", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float NormalAttributeWeight = 16.0f;

	/** Influence of tangents/bitangents on the attribute-aware quadric. */
	UPROPERTY(EditAnywhere, Category = "Simplification|Advanced", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float TangentAttributeWeight = 0.1f;

	/** Influence of vertex colors on the attribute-aware quadric. */
	UPROPERTY(EditAnywhere, Category = "Simplification|Advanced", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float ColorAttributeWeight = 0.1f;

	/** Influence of UVs on the attribute-aware quadric. */
	UPROPERTY(EditAnywhere, Category = "Simplification|Advanced", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float TexCoordAttributeWeight = 0.5f;

	/**
	 * Influence of weight-map layers on the attribute-aware quadric. 0 disables weight layers
	 * (matching the library default); the historical transformer default of 0.2 enables them.
	 */
	UPROPERTY(EditAnywhere, Category = "Simplification|Advanced", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float WeightLayerWeight = 0.2f;
};

namespace UE::MeshPartition
{
	/** Stores Hausdorff distances for simplified mesh */
	struct FSimplifyMeasuredDeviation
	{
		// Max of simplified->original and original->simplified distances.
		double SymmetricMaxDeviation = 0.0;

		// Simplified->original max distance. Diverges from symmetric when features are dropped entirely.
		double OneSidedMaxDeviation = 0.0;
	};

	/**
	 * Apply the attribute-aware QEM simplifier to EditMesh in place.
	 * @param bFullyConstrainOpenBoundary Lock open-boundary edges/verts so the boundary is bit-exact in the output.
	 * @param InFullyConstrainedVerts Optional set of vertex IDs to fully constrain.
	 * @param InDensityWeightLayer    Optional per-vertex weight channel used with InRelativeDensity to bias the per-edge target length / geometric error of the active termination criterion.
	 * @param InRelativeDensity       >0 preserves detail in high-weight regions; <0 simplifies them more.
	 * @param OutMeasuredDeviation    If non-null, stores Hausdorff distances vs the pre-simplification surface.
	 */
	UE_API void SimplifyDynamicMesh(
		UE::Geometry::FDynamicMesh3& EditMesh,
		const FMeshPartitionSimplifyCoreParams& SimplifySettings,
		bool bShouldRecomputeNormals,
		bool bShouldRecomputeTangents,
		bool bFullyConstrainOpenBoundary = false,
		const TSet<int32>* InFullyConstrainedVerts = nullptr,
		const UE::Geometry::FDynamicMeshWeightAttribute* InDensityWeightLayer = nullptr,
		float InRelativeDensity = 0.f,
		FSimplifyMeasuredDeviation* OutMeasuredDeviation = nullptr);

} // namespace UE::MeshPartition

#undef UE_API
