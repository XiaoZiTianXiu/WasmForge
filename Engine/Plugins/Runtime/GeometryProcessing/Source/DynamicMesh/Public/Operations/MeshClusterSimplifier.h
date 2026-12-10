// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GeometryTypes.h"
#include "IndexTypes.h"
#include "Clustering/FaceNormalClustering.h"
#include "MeshAdapter.h"

class FProgressCancel;

namespace UE::Geometry
{

class FDynamicMesh3;

namespace MeshClusterSimplify
{

struct FSimplifyOptions
{
	// Vertices within this distance are allowed to be replaced with a single vertex
	double TargetEdgeLength = 1;

	// Optionally locally scales the simplifier's TargetEdgeLength on a per-vertex basis
	// If provided, the target edge length at a vertex VID will be TargetEdgeLength * OptionalTargetEdgeLengthScale(VID)
	TFunction<double(int32)> OptionalTargetEdgeLengthScale = nullptr;

	// If > 0, number of passes to attempt to make sure the simplification does not fully delete islands of the mesh.
	// In areas that would be deleted (because the region is smaller than the TargetEdgeLength),
	// the target edge length will instead be locally reduced to half the local max in-cluster distance,
	// and clustering will be re-run.
	// This does not guarantee all clusters will be preserved: Use a higher number of passes to reducing the 
	// likelihood of losing mesh components/connectivity, for additional cost & more vertices in the result.
	int32 MaxPreserveCollapsedClusterPasses = 3;

	// If > 0, boundary vertices w/ incident boundary edge angle greater than this (in degrees) will be kept in the output
	double FixBoundaryAngleTolerance = 45;

	// Constraint levels control what simplifications are allowed
	// Ordered from most-constrained to least-constrained
	enum class EConstraintLevel : uint8
	{
		// Fixed vertices/edges will generally be preserved in the output, as they will each be given their own cluster
		Fixed,
		// Constrained vertices/edges may be simplified, but the edge flow should be preserved
		// A vertex at an intersection of more than two constrained edges will be automatically preserved as 'Fixed'
		Constrained,
		// No constraints / ok to simplify as much as possible
		Free,
		// The count of total constraint levels, used for iterating over the levels. (Not itself a valid constraint level)
		MAX
	};

	struct FPreserveFeatures
	{
		// Mesh boundaries
		EConstraintLevel Boundary = EConstraintLevel::Constrained;
		// Seam types
		EConstraintLevel UVSeam = EConstraintLevel::Constrained;
		EConstraintLevel NormalSeam = EConstraintLevel::Constrained;
		EConstraintLevel TangentSeam = EConstraintLevel::Free;
		EConstraintLevel ColorSeam = EConstraintLevel::Constrained;
		// Material ID boundaries
		EConstraintLevel Material = EConstraintLevel::Constrained;
		// PolyGroup ID boundaries
		EConstraintLevel PolyGroup = EConstraintLevel::Constrained;

		// Helper to set all seam types to the same constraint level
		void SetSeamConstraints(EConstraintLevel Level)
		{
			UVSeam = Level;
			NormalSeam = Level;
			TangentSeam = Level;
			ColorSeam = Level;
		}
	};

	// Manage which feature edge types we try to retain in the simplified result
	FPreserveFeatures PreserveEdges{};

	// Whether to attempt to transfer attributes to the result mesh
	bool bTransferAttributes = true;

	// Whether to attempt to transfer triangle groups (PolyGroups) to the result mesh
	bool bTransferGroups = true;


};

/**
 * Makes a simplified copy of the input mesh
 * 
 * This cluster simplify method first clusters vertices locally by distance (calculated along mesh edges), and creates new triangles
 * from the connectivity of the clusters. i.e., it is a triangulation of the dual of the graph voronoi diagram over mesh edges.
 * 
 * To preserve feature edges:
 * (1) constrained / feature-edge vertices are prioritized as cluster 'seeds,' and 
 * (2) clusters are grown along feature edges first, then free edges after -- and growth over 'free' edges cannot claim 'constrained' vertices.
 * This locks in clusters along 'constrained' feature edges.
 * 
 * Note that mesh features can be lost if the clusters are large enough that the graph becomes degenerate
 *  -- e.g., if a mesh island has so few clusters that the graph connectivity does not contain triangles.
 * 
 * 
 * @param InMesh The mesh to simplify
 * @param OutSimplifiedMesh This mesh will store the simplified result mesh
 * @param SimplifyOptions Options controlling simplification
 * @return true on success
 */
bool DYNAMICMESH_API Simplify(const FDynamicMesh3& InMesh, FDynamicMesh3& OutSimplifiedMesh, const FSimplifyOptions& SimplifyOptions);

/**
 * Adapter for producing an output simplified triangle mesh in any target triangle mesh structure
 */
struct FResultMeshAdapter
{
	// Add a vertex to the result mesh, and return its ID
	TFunction<int32(FVector3d)> AppendVertex;

	// Add a triangle to the result mesh, and return its ID
	// Note this method should follow the same error conventions as FDynamicMesh3, so
	//  if it refuses to add a non-manifold triangle, it should return FDynamicMesh3::NonManifoldID
	TFunction<int32(FIndex3i)> AppendTriangle;

	// Clear the current mesh from the results
	TFunction<void()> Clear;

	// Accessor for vertices
	TFunction<FVector3d(int32)> GetVertex;
	// Accessor for triangles
	TFunction<FIndex3i(int32)> GetTriangle;

	// Initialize the adapter from a mesh type that has the same basic interface
	// Note that for attributes to transfer, the optional attribute transfer methods must be implemented separately
	template<typename MeshType>
	void Init(MeshType* Mesh)
	{
		AppendVertex = [Mesh](FVector3d V) -> int32
			{
				return Mesh->AppendVertex(V);
			};
		AppendTriangle = [Mesh](FIndex3i T) -> int32
			{
				return Mesh->AppendTriangle(T);
			};
		Clear = [Mesh]() -> void
			{
				Mesh->Clear();
			};
		GetVertex = [Mesh](int32 VID) -> FVector3d
			{
				return Mesh->GetVertex(VID);
			};
		GetTriangle = [Mesh](int32 TID) -> FIndex3i
			{
				return Mesh->GetTriangle(TID);
			};
	}

	// Attribute transfer methods; if not provided, attributes will not be transferred
	TFunction<void(TConstArrayView<int32> ResultToSourceVertexID)> TransferPerVertexAttributes;
	TFunction<void(TConstArrayView<int32> ResultToSourceTriangleID)> TransferPerTriangleAttributes;
	// TODO: also provide a generic transfer method for attributes that may have seams (such as UVs)
};

// Simplify an input mesh provided by the general triangle mesh adapter, placing the result in an output mesh via a similar adapter interface
// Note: The output mesh must not be aliased with input mesh data
bool DYNAMICMESH_API Simplify(const FTriangleMeshAdapterd& InMesh, FResultMeshAdapter& OutSimplifiedMesh, const FSimplifyOptions& SimplifyOptions);

/**
 * Mapping from a cluster-simplified representation back to a source mesh.
 *
 * Indexing conventions:
 *  - "Cluster VID" (ClusterVID) -- index into ClusterToVID / ClusterVtx* arrays
 *  - "Source VID" -- index into the source mesh; also indexes into SourceVtxTo* arrays (sized to source MaxVertexID)
 *
 * Note: each source vertex's bary reference is found by locally searching neighboring cluster triangles;
 * we intentionally don't do a wider search to keep the mapping topologically similar.
 */
struct FClusterToSourceMesh
{
	// Maps cluster VID -> source mesh VID (cluster vertices are a subset of source vertices)
	TArray<int32> ClusterToVID;
	// Triangles of the cluster mesh, indexed by cluster VIDs
	TArray<FIndex3i> ClusterTriangles;

	// Per-source-vertex barycentric reference, indexed by source VID. Each FIndex3i names the 3, 2, or 1 cluster VID(s)
	// of the triangle, edge, or vertex that the source VID maps onto (or all INDEX_NONE if the source VID is not valid).
	// Within an FIndex3i, the valid VIDs are always first, with trailing INDEX_NONE for invalid entries.
	// SourceVtxToClusterWeights holds the matching barycentric weights.
	TArray<FIndex3i> SourceVtxToClusters;
	TArray<FVector3d> SourceVtxToClusterWeights;

	// Per-cluster-VID adjacency: vertex-to-vertex neighbors in the cluster mesh
	TArray<TArray<int32, TInlineAllocator<12>>> ClusterVtxVtxNeighbors;
	// Per-cluster-VID adjacency: vertex-to-triangle neighbors in the cluster mesh
	TArray<TArray<int32, TInlineAllocator<12>>> ClusterVtxTriNeighbors;
	// Per-cluster-VID constraint level inherited from the source vertex
	TArray<FSimplifyOptions::EConstraintLevel> ClusterVtxConstraints;

	// Clear all member arrays, preserving allocated capacity for reuse across repeated solves
	void Reset()
	{
		ClusterToVID.Reset();
		ClusterTriangles.Reset();
		SourceVtxToClusters.Reset();
		SourceVtxToClusterWeights.Reset();
		ClusterVtxVtxNeighbors.Reset();
		ClusterVtxTriNeighbors.Reset();
		ClusterVtxConstraints.Reset();
	}
};

// Cluster-simplify the input mesh and produce a FClusterToSourceMesh mapping the coarsened cluster mesh
// back to the source mesh (instead of building a standalone simplified mesh).
// Only the clustering options apply (TargetEdgeLength, OptionalTargetEdgeLengthScale, PreserveEdges,
// MaxPreserveCollapsedClusterPasses, FixBoundaryAngleTolerance); the bTransferAttributes / bTransferGroups
// flags have no effect here, as this produces a cluster topology + barycentric mapping, not an attributed mesh.
bool DYNAMICMESH_API SimplifyToClusterMapping(const FDynamicMesh3& InMesh, FClusterToSourceMesh& OutClusterMapping, const FSimplifyOptions& SimplifyOptions);
bool DYNAMICMESH_API SimplifyToClusterMapping(const FTriangleMeshAdapterd& InMesh, FClusterToSourceMesh& OutClusterMapping, const FSimplifyOptions& SimplifyOptions);

// Options controlling construction of a multi-level cluster hierarchy via BuildClusterHierarchy
struct FHierarchyOptions
{
	FHierarchyOptions()
	{
		// Typically we only want boundaries preserved in the hierarchy, e.g. for multi-grid solve uses
		LevelSimplifyOptions.PreserveEdges.SetSeamConstraints(FSimplifyOptions::EConstraintLevel::Free);
		LevelSimplifyOptions.PreserveEdges.Material = FSimplifyOptions::EConstraintLevel::Free;
		LevelSimplifyOptions.PreserveEdges.PolyGroup = FSimplifyOptions::EConstraintLevel::Free;
	}

	// Base simplify options for every level (TargetEdgeLength is set per level by the schedule below).
	// Constrains (but does not fix) mesh boundaries by default.
	// Note: We do not support constraining non-boundary attributes beyond the first hierarchy level currently.
	FSimplifyOptions LevelSimplifyOptions;

	// Target edge length for the first coarsening (source -> level 1), can be set based on mesh edge lengths
	double LevelOneEdgeLength = 1.0;

	// Multiplier applied to TargetEdgeLength each subsequent level (and each retry), should be > 1
	double EdgeLengthScalePerLevel = 2.0;

	// Stop coarsening once the current cluster has at or below this many vertices.
	int32 MinClusterVertexCount = 50;

	// Hard cap on hierarchy levels; coarsening may stop earlier (via MinClusterVertexCount or MinCoarseningFactor/MaxRetriesPerLevel)
	int32 MaxLevels = 8;

	// A new level must reach <= this fraction of the level below it; otherwise the target is grown and the
	// coarsening retried (up to MaxRetriesPerLevel).
	// Can help to avoids redundant / un-coarsened levels. Set >= 1.0 to disable.
	double MinCoarseningFactor = 0.9;

	// Max extra coarsening attempts (each at a grown target) when a level simplification reduces vertices by less than MinCoarseningFactor
	int32 MaxRetriesPerLevel = 3;
};

/**
 * A multi-level hierarchy of cluster simplifications, fine -> coarse. To transfer a per-vertex quantity
 * between resolutions (e.g. multi-grid restriction/prolongation), compose the per-level
 * FClusterToSourceMesh::SourceVtxToClusters barycentric maps across the levels.
 */
struct FClusterHierarchy
{
	// Levels[I] maps from I to I+1, where 0 is the unsimplified source mesh
	TArray<FClusterToSourceMesh> Levels;

	// Sanity-checking method tests for internal consistency. Note an empty hierarchy is valid.
	bool DYNAMICMESH_API CheckValidity(int32 SourceMaxVertexID) const;
};

/**
 * Build a multi-level cluster hierarchy by repeatedly applying SimplifyToClusterMapping, treating each
 * level's cluster mesh as the source for the next coarsening step.
 *
 * @return true on success (output is valid even if zero levels were produced)
 */
bool DYNAMICMESH_API BuildClusterHierarchy(
	const FDynamicMesh3& InMesh,
	FClusterHierarchy& OutHierarchy,
	const FHierarchyOptions& Options);

} // end namespace UE::Geometry
} // end namespace UE
