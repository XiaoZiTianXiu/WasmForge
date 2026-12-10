// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Math/Vector.h"
#include "Misc/TVariant.h"


#define UE_API MUTABLERUNTIME_API

/**
 * Builds half edge connectivity with the FSkeletalMeshHalfEdgeBuffer layout for one render section of a generated skeletal
 * mesh, from its positions and indices before they are copied to the render buffers. Used by the GPU skin cache to recompute
 * tangents. SkeletalMeshConversionUtils builds the LODs from the Mutable meshes, one section at a time.
 *
 * Differences with SkeletalMeshHalfEdgeUtility::BuildHalfEdgeBuffers:
 * - Vertices are the same point if their positions are equal, like in the engine builder, but -0.0 and +0.0 are always equal.
 *   The engine builder hashes the position bits, so it usually keeps them apart.
 * - Each render section is built independently. Twin edges are never shared between sections, which matches the GPU skin
 *   cache gather pass that clamps the walk to the section triangles.
 * - Twins only pair edges with opposite winding. Non-manifold edges pair the triangles with the closest normals and never
 *   pair mirrored duplicate triangles (double sided geometry).
 * - Triangles with coincident corners (degenerate or collapsed placeholder triangles) have no twins and are not used as head edges.
 * - The head edge search walks across UV seams, so vertices on a seam and a border start their fan at the border.
 */
namespace UE::Mutable::Private::SkeletalMeshHalfEdgeBuilder
{
	/** Triangle list of a section, with the 16 or 32 bit indices of the render index buffer. */
	using FSectionIndices = TVariant<TConstArrayView<uint16>, TConstArrayView<uint32>>;

	inline int32 GetNumIndices(const FSectionIndices& Indices)
	{
		return Indices.IsType<TConstArrayView<uint16>>() ? Indices.Get<TConstArrayView<uint16>>().Num() : Indices.Get<TConstArrayView<uint32>>().Num();
	}

	/**
	 * Builds the half edges of one render section. Only reads and writes the given views, so sections can be built in parallel.
	 * @param Positions - Vertices of the section, packed like the render position buffer.
	 * @param Indices - Triangle list of the section.
	 * @param SourceBaseVertex - Index value of Positions[0]. The indices of a mesh with several sections refer to the vertices
	 *                           of the whole mesh.
	 * @param BaseEdge - First index of the section in the LOD index buffer. The output edges are LOD global, like the render
	 *                   buffers expect.
	 * @param OutVertexToEdge - Head edge of each vertex, one per position. INDEX_NONE for vertices without valid triangles.
	 * @param OutEdgeToTwinEdge - Twin of each edge, one per index. INDEX_NONE for edges without a twin.
	 * @return false if an index is outside Positions. The outputs are undefined then.
	 */
	UE_API bool BuildHalfEdges(
		TConstArrayView<FVector3f> Positions,
		const FSectionIndices& Indices,
		uint32 SourceBaseVertex,
		uint32 BaseEdge,
		TArrayView<int32> OutVertexToEdge,
		TArrayView<int32> OutEdgeToTwinEdge);
}

#undef UE_API
