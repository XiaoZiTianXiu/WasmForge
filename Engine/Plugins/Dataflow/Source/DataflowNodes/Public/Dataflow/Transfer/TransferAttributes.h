// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GeometryTypes.h"
#include "UObject/NameTypes.h"
#include "TransformTypes.h"
#include "Dataflow/Transfer/AttributeProxies.h"

// Forward declarations
class FProgressCancel;

namespace UE::Geometry
{
	class FDynamicMesh3;
	template<typename MeshType> class TMeshAABBTree3;
	typedef TMeshAABBTree3<FDynamicMesh3> FDynamicMeshAABBTree3;
	class FMeshNormals;
}


namespace UE
{
namespace Geometry
{

/**
 * Stores the result of a closest-point query on a mesh surface. Used internally by FTransferAttributes to record which triangle a projected
 * point landed on and its position within that triangle.
 */
struct FClosestSample
{
	/** Index of the triangle that contains the closest point. Set to IndexConstants::InvalidID when no match was found. */
	int32 TriID = IndexConstants::InvalidID; 
	/** Barycentric coordinates of the closest point relative to the vertices of TriID. */
	FVector3d Bary = FVector3d::ZeroVector;
};

/**
 * Transfers vertex and/or triangle attributes from one mesh (source) to another (target).
 *
 * This class generalizes FTransferBoneWeights to support arbitrary attribute types including skin weights, morph targets, polygroups,
 * and triangle labels.
 * Attributes to transfer are registered as proxy objects (FVertexProxy / FTriangleProxy) before calling TransferAttributesToMesh.
 *
 * @experimental Available since UE 5.8; the API may change without notice.
 */

class UE_EXPERIMENTAL(5.8, "Generic attribute transfer is experimental while under active development.") FTransferAttributes
{
public:
	/**
	 * Constructs the operator with a mandatory source mesh and an optional pre-built BVH.
	 * Providing a BVH is an optimization when the same source mesh is used for multiple targets.
	 *
	 * @param InSourceMesh  The mesh whose attributes will be sampled. Must outlive this object.
	 * @param InSourceBVH   Optional pre-built spatial acceleration structure for InSourceMesh.
	 *                      If null, an internal BVH is constructed on the first transfer call.
	 */
	FTransferAttributes(const FDynamicMesh3* InSourceMesh, const FDynamicMeshAABBTree3* InSourceBVH = nullptr);
	
	virtual ~FTransferAttributes();
	
	/**
	 * Validates that all required inputs are set before running the transfer.
	 * @return EOperationValidationResult::Ok if the operator is ready to run.
	 */
	virtual EOperationValidationResult Validate();
	
	/**
	 * Executes the configured attribute transfer, writing results into InOutTargetMesh.
	 * All registered vertex and triangle proxies are applied in order.
	 *
	 * @param InOutTargetMesh  The mesh to receive the transferred attributes.
	 * @return true on success, false if the operation was cancelled or an error occurred.
	 */
	virtual bool TransferAttributesToMesh(FDynamicMesh3& InOutTargetMesh);

	/**
	 * Constructs a vertex proxy of type T in-place at the end of VertexProxies.
	 * @tparam T        One of the types contained in FVertexProxy (e.g. FSkinWeightsProxy).
	 * @param Args      Constructor arguments forwarded to T.
	 */
	template<typename T, typename... ArgTypes>
	void AddVertexProxy(ArgTypes&&... Args)
	{
		VertexProxies.Emplace(FVertexProxy(TInPlaceType<T>(), Forward<ArgTypes>(Args)...));
	}
	
	/**
	 * Constructs a triangle proxy of type T in-place at the end of TriangleProxies.
	 *
	 * @tparam T        One of the types contained in FTriangleProxy (e.g. FPolygroupProxy).
	 * @param Args      Constructor arguments forwarded to T.
	 */
	template<typename T, typename... ArgTypes>
	void AddTriangleProxy(ArgTypes&&... Args)
	{
		TriangleProxies.Emplace(FTriangleProxy(TInPlaceType<T>(), Forward<ArgTypes>(Args)...));
	}

	/**
	 * Optional subset of target mesh vertices to transfer weights to.
	 * If left empty, skin weights will be transferred to all target mesh vertices.
	 */
	TArray<int32> TargetVerticesSubset;

	/**
	 * Optional subset of target mesh triangles to consider during triangle-level attribute transfer.
	 * If empty, all triangles in the target mesh are processed.
	 */
	TArray<int32> TargetTrianglesSubset;

	/** Set this to be able to cancel the running operation. */
	FProgressCancel* Progress = nullptr;

	/** Enable/disable multi-threading. */
	bool bUseParallel = true;

	/** Transform applied to the input target mesh or target point before transfer. */
	FTransformSRT3d TargetToWorld = FTransformSRT3d::Identity();
	
	enum class ETransferMethod : uint8
	{
        // For every vertex on the target mesh, find the closest point on the surface of the source mesh. If that point 
        // is within the SearchRadius, and their normals differ by less than the NormalThreshold, then we directly copy  
        // the weights from the source point to the target mesh vertex.
		ClosestPointOnSurface = 0,

        // Same as the ClosestPointOnSurface but for all the vertices we didn't copy the weights directly, automatically 
		// compute the smooth weights.
		Inpaint = 1
	};
	
	/** The transfer method to transfer data. */
	ETransferMethod TransferMethod = ETransferMethod::ClosestPointOnSurface;

	/**  Radius for searching the closest point. If negative, all points are considered. */
	double SearchRadius = -1;

	/** 
	 * Maximum angle (in radians) difference between target and source point normals to be considered a match. 
	 * If negative, normals are ignored.
	 */
	double NormalThreshold = -1;
	
	/** 
	 * If true, when the closest point doesn't pass the normal threshold test, will try again with a flipped normal. 
	 * This helps with layered meshes where the "inner" and "outer" layers are close to each other but whose normals 
	 * are pointing in the opposite directions. 
	 */
	bool LayeredMeshSupport = false;

	/** The number of optional post-processing smoothing iterations applied to the vertices without the match. */
	int32 NumSmoothingIterations = 0; 

	/** The strength of each post-processing smoothing iteration. */
	float SmoothingStrength = 0.0f;

	/** If true, will use the intrinsic Delaunay mesh to construct sparse Cotangent Laplacian matrix. */
	bool bUseIntrinsicLaplacian = false;

	/** 
	 * Optional mask where if ForceInpaint[VertexID] != 0 we want to force the value for the vertex to be computed  
	 * automatically.
	 * 
	 * @note Only used when TransferMethod == ETransferMethod::Inpaint.
	 * 		 The size must be equal to the InTargetMesh.MaxVertexID(), otherwise the mask is ignored.
	 */
	TArray<float> ForceInpaint;

private:

	/** Ordered list of vertex-level attribute proxies (skin weights, morph targets) to be applied during transfer. */
	TArray<FVertexProxy> VertexProxies;

	/** Ordered list of triangle-level attribute proxies (polygroups, triangle labels) to be applied during transfer. */
	TArray<FTriangleProxy> TriangleProxies;
	
	/** Output bitmask: MatchedVertices[VertexID] is true for every target VERTICES whose closest source triangle was found. */
	TBitArray<> MatchedVertices;
	
	/** Output bitmask: MatchedTriangles[TriangleID] is true for every target triangle whose closest source triangle was found. */
	TBitArray<> MatchedTriangles;

	/** Source mesh we are transferring colors from. */
	const FDynamicMesh3* SourceMesh = nullptr;
	
	/** 
	 * The caller can optionally specify the source mesh BVH in case this operator is run on multiple target meshes 
	 * while the source mesh remains the same. Otherwise BVH tree will be computed.
	 */
	const FDynamicMeshAABBTree3* SourceBVH = nullptr;
	
	/** If the caller doesn't pass BVH for the source mesh then we compute one. */
	TUniquePtr<FDynamicMeshAABBTree3> InternalSourceBVH;

	/** If the source mesh doesn't have per-vertex normals then compute them */
	TUniquePtr<FMeshNormals> InternalSourceMeshNormals;

	/**
	 * Returns the closest point on the source mesh surface to InPoint, filtered by InNormal when NormalThreshold >= 0.
	 * The result triangle ID is set to InvalidID when no match satisfies the configured constraints.
	 *
	 * @param InPoint   Query point in world space.
	 * @param InNormal  Query normal used for the normal-angle filter. Ignored when NormalThreshold < 0.
	 * @param GetSourceNormal  Returns the source normal to compare InNormal against, for the matched sample. It must be the same kind of
	 *                         normal as InNormal: SourceInterpolatedVertexNormal for a vertex normal, SourceFaceNormal for a face normal.
	 * @return FClosestSample with the enclosing triangle ID and barycentric coordinates, or InvalidID if no match.
	 */
	FClosestSample GetClosestSample(const FVector3d& InPoint, const FVector3f& InNormal, TFunctionRef<FVector3f(const FClosestSample&)> GetSourceNormal) const;

	FVector3f SourceInterpolatedVertexNormal(const FClosestSample& Sample) const;

	FVector3f SourceFaceNormal(const FClosestSample& Sample) const;
	
    /** @return if true, abort the computation. */
	bool Cancelled();
	
	/**
	 * Find the closest point on the surface of the source mesh and return the ID of the triangle containing it and its
	 * barycentric coordinates.
	 *
	 * @return true if point is found, false otherwise
	 */
	bool FindClosestPointOnSourceSurface(const FVector3d& InPoint, const FTransformSRT3d& InToWorld, int32& OutTriID, FVector3d& OutBary) const;
	
	/**
	 * Drives the full closest-point transfer: processes both vertex proxies and triangle proxies.
	 * Called internally by TransferAttributesToMesh when TransferMethod == ClosestPointOnSurface.
	 *
	 * @param InOutTargetMesh          Mesh being modified.
	 * @param InTargetMeshNormals      Per-vertex normals for the target mesh, used for normal-angle filtering.
	 * @return true on success, false if the operation was cancelled or an error occurred.
	 */
	bool TransferUsingClosestPoint(FDynamicMesh3& InOutTargetMesh, const TUniquePtr<FMeshNormals>& InTargetMeshNormals);

	/**
	 * Drives the inpaint transfer for vertex proxies: seeds known values with the closest-point match, then
	 * smoothly interpolates values for the unmatched vertices via the shared InpaintVertexValues solver.
	 * Called internally by TransferAttributesToMesh when TransferMethod == Inpaint.
	 *
	 * @param InOutTargetMesh      Mesh being modified.
	 * @param InTargetMeshNormals  Per-vertex normals for the target mesh, used for normal-angle filtering.
	 * @return true on success, false if the operation was cancelled or an error occurred (matches TransferUsingClosestPoint's convention).
	 */
	bool TransferUsingInpaint(FDynamicMesh3& InOutTargetMesh, const TUniquePtr<FMeshNormals>& InTargetMeshNormals);

	/**
	 * Iterates over target vertices (or TargetVerticesSubset), finds the closest source surface point for each,
	 * and dispatches to all registered vertex proxies.
	 *
	 * @param InOutTargetMesh          Mesh being modified; vertex attributes are written here.
	 * @param InTargetMeshNormals      Per-vertex normals for the target mesh used in normal filtering.
	 * @return Number of target vertices that were successfully matched to a source surface point.
	 */
	int32 TransferVerticesUsingClosestPoint(FDynamicMesh3& InOutTargetMesh, const TUniquePtr<FMeshNormals>& InTargetMeshNormals);
	
	/**
	 * Iterates over target triangles (or TargetTrianglesSubset), finds the closest source triangle for each,
	 * and dispatches to all registered triangle proxies.
	 *
	 * @param InOutTargetMesh  Mesh being modified; triangle attributes are written here.
	 * @return Number of target triangles that were successfully matched to a source triangle.
	 */
	int32 TransferTrianglesUsingClosestPoint(FDynamicMesh3& InOutTargetMesh);
};
	

} // end namespace UE::Geometry
} // end namespace UE
