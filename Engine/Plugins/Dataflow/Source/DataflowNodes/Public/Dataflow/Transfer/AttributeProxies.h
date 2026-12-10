// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "DynamicMesh/DynamicBoneAttribute.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicVertexSkinWeightsAttribute.h"
#include "Misc/TVariant.h"

namespace UE::Geometry
{
	class FDynamicMesh3;
	struct FInpaintVertexValueEntry;
}

namespace UE
{
namespace Geometry
{

/**
 * Proxy that transfers a single named skin-weight attribute from a source FDynamicMesh3 to a target mesh.
 * Weights are blended using barycentric interpolation over the source triangle found at each target vertex.
 * Optionally remaps bone indices when the source and target skeletons differ.
 *
 * @experimental Available since UE 5.8; the API may change without notice.
 */
struct UE_EXPERIMENTAL(5.8, "Generic attribute transfer is experimental while under active development.") FSkinWeightsProxy
{
	/**
	 * Configuration options for FSkinWeightsProxy.
	 */
	struct FSkinWeightsProxyOptions
	{
		FSkinWeightsProxyOptions()
			: MaxNumInfluences(AnimationCore::MaxInlineBoneWeightCount)
			, bNormalizeToOne(true)
		{}

		/** Maximum number of bone influences kept per vertex after blending. Excess influences are pruned. */
		const int32 MaxNumInfluences = AnimationCore::MaxInlineBoneWeightCount;
		/**
		 * Maps each source bone index to its bone name.
		 * Must be provided (together with TargetBoneToIndex) when transferring across skeletons with different index layouts.
		 * May be empty when source and target share identical bone indices.
		 */
		TArray<FName> SourceIndexToBone;
		/**
		 * Maps each bone name to its index in the target skeleton.
		 * Must be provided (together with SourceIndexToBone) when transferring across skeletons with different index layouts.
		 * May be empty when source and target share identical bone indices.
		 */
		TMap<FName, FBoneIndexType> TargetBoneToIndex;
		/** If true, blended weights are renormalized to sum to 1 after interpolation and remapping. */
		bool bNormalizeToOne = true;
	};

	/**
	 * Constructs a proxy bound to the given source skin-weight attribute.
	 *
	 * @param InAttribute  Source attribute to read from. Must not be null.
	 * @param InDstName    Name of the attribute to write on the destination mesh.
	 * @param InOptions    Optional configuration controlling bone remapping and normalization.
	 */
	FSkinWeightsProxy(
		const FDynamicMeshVertexSkinWeightsAttribute* InAttribute,
		const FName InDstName,
		const FSkinWeightsProxyOptions& InOptions = FSkinWeightsProxyOptions());

	/**
	 * Looks up or creates the named skin-weight attribute on InDstMesh.
	 * If the attribute already exists it is reused; otherwise a new one is allocated and attached.
	 *
	 * @param InDstMesh  Destination mesh to query/modify.
	 * @return true on success, false if the attribute could not be created.
	 */
	bool GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh);

	/**
	 * Blends the skin weights of the three triangle vertices using BaryWeights, optionally remaps
	 * bone indices from the source skeleton to the target skeleton, and writes the result to VertexID.
	 * Must be called after GetOrCreateDestAttribute.
	 *
	 * @param VertexID     Target mesh vertex to write the blended weights to.
	 * @param Triangle     Indices of the three source mesh vertices forming the enclosing triangle.
	 * @param BaryWeights  Barycentric blend weights (sum to 1) for the three triangle vertices.
	 */
	void Transfer(const int32 VertexID, const FIndex3i& Triangle, const FVector3f& BaryWeights) const;

	/**
	 * Number of value channels used when inpainting skin weights: one channel per bone in the target
	 * skeleton (channel index == bone index). Returns 0 if the destination mesh has no bone attributes.
	 * Must be called after GetOrCreateDestAttribute.
	 */
	int32 GetNumInpaintChannels() const;

	/**
	 * Reads the known (already matched) skin weights at VertexID and appends them as sparse
	 * (VertexID, bone index, weight) constraint entries for the inpaint solve.
	 * Must be called after GetOrCreateDestAttribute.
	 */
	void GatherInpaintConstraint(const int32 VertexID, TArray<FInpaintVertexValueEntry>& OutEntries) const;

	/**
	 * Writes solved per-bone weights back to VertexID. Channels are (bone index, weight) pairs.
	 * Must be called after GetOrCreateDestAttribute.
	 */
	void ApplyInpaintValues(const int32 VertexID, TConstArrayView<TPair<int32, double>> Channels) const;

	/** Read-only pointer to the source skin-weight attribute. */
	const FDynamicMeshVertexSkinWeightsAttribute* SrcAttribute = nullptr;
	/** Pointer to the destination attribute on the target mesh; populated by GetOrCreateDestAttribute. */
	FDynamicMeshVertexSkinWeightsAttribute* DstAttribute = nullptr;
	/** Name used to look up or create the destination attribute on the target mesh. */
	FName DstName = NAME_None;
	/** Options supplied at construction time. */
	FSkinWeightsProxyOptions Options;
};

/**
 * Proxy that transfers a single named morph-target delta attribute from a source FDynamicMesh3 to a target mesh.
 * Per-vertex position deltas are blended via barycentric interpolation over the enclosing source triangle.
 *
 * @experimental Available since UE 5.8; the API may change without notice.
 */
struct UE_EXPERIMENTAL(5.8, "Generic attribute transfer is experimental while under active development.") FMorphTargetProxy
{
	/**
	 * Constructs a proxy bound to the given source morph-target attribute.
	 *
	 * @param InAttribute  Source attribute to read from. Must not be null.
	 * @param InDstName    Name of the morph-target attribute to write on the destination mesh.
	 */
	FMorphTargetProxy(const FDynamicMeshMorphTargetAttribute* InAttribute, const FName InDstName);

	/**
	 * Looks up or creates the named morph-target attribute on InDstMesh.
	 *
	 * @param InDstMesh  Destination mesh to query/modify.
	 * @return true on success, false if the attribute could not be created.
	 */
	bool GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh);

	/**
	 * Linearly interpolates the morph-target position deltas of the three triangle vertices using BaryWeights
	 * and writes the resulting delta to VertexID on the destination attribute.
	 * Must be called after GetOrCreateDestAttribute.
	 *
	 * @param VertexID     Target mesh vertex to write the interpolated delta to.
	 * @param Triangle     Indices of the three source mesh vertices forming the enclosing triangle.
	 * @param BaryWeights  Barycentric blend weights (sum to 1) for the three triangle vertices.
	 */
	void Transfer(const int32 VertexID, const FIndex3i& Triangle, const FVector3f& BaryWeights) const;

	/** Morph-target deltas have three value channels (X, Y, Z). */
	int32 GetNumInpaintChannels() const;

	/**
	 * Reads the known (already matched) morph delta at VertexID and appends it as sparse
	 * (VertexID, component, value) constraint entries for the inpaint solve.
	 * Must be called after GetOrCreateDestAttribute.
	 */
	void GatherInpaintConstraint(const int32 VertexID, TArray<FInpaintVertexValueEntry>& OutEntries) const;

	/**
	 * Writes the solved morph delta back to VertexID. Channels are (component, value) pairs
	 * any component not present in Channels is left at zero.
	 * Must be called after GetOrCreateDestAttribute.
	 */
	void ApplyInpaintValues(const int32 VertexID, TConstArrayView<TPair<int32, double>> Channels) const;

	/** Read-only pointer to the source morph-target attribute. */
	const FDynamicMeshMorphTargetAttribute* SrcAttribute = nullptr;
	/** Pointer to the destination attribute on the target mesh; populated by GetOrCreateDestAttribute. */
	FDynamicMeshMorphTargetAttribute* DstAttribute = nullptr;

	/** Name used to look up or create the destination attribute on the target mesh. */
	FName DstName = NAME_None;
};

/**
 * Variant holding any per-vertex attribute proxy.
 * FTransferAttributes stores an array of these to dispatch transfers across different attribute types without virtual dispatch.
 */
using FVertexProxy = TVariant<
	FSkinWeightsProxy,
	FMorphTargetProxy
>;

/**
 * Proxy that copies a single named polygroup layer from source triangles to matching target triangles.
 * Polygroup values are discrete integer labels, so no interpolation is performed; the value of the
 * closest source triangle is assigned directly.
 *
 * @experimental Available since UE 5.8; the API may change without notice.
 */
struct UE_EXPERIMENTAL(5.8, "Generic attribute transfer is experimental while under active development.") FPolygroupProxy
{
	/**
	 * Constructs a proxy bound to the given source polygroup attribute.
	 *
	 * @param InAttribute  Source attribute to read from. Must not be null.
	 * @param InDstName    Name of the polygroup layer to write on the destination mesh.
	 */
	FPolygroupProxy(const FDynamicMeshPolygroupAttribute* InAttribute, const FName InDstName);

	/**
	 * Constructs a proxy bound to the default polygroup (the triangle groups) of the given source mesh.
	 *
	 * @param InSrcMesh  Source mesh whose triangle groups are read. Must not be null, must have triangle groups
	 *                   and must outlive the proxy.
	 * @param InDstName  Name of the polygroup layer to write on the destination mesh.
	 */
	FPolygroupProxy(const FDynamicMesh3* InSrcMesh, const FName InDstName);

	/**
	 * Finds the named polygroup layer on InDstMesh, or appends a new layer if it does not exist.
	 *
	 * @param InDstMesh  Destination mesh to query/modify.
	 * @return true on success, false if the layer could not be found or created.
	 */
	bool GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh);

	/**
	 * Copies the polygroup value from SrcTriangleID on the source attribute to DstTriangleID on the
	 * destination attribute. Must be called after GetOrCreateDestAttribute.
	 *
	 * @param SrcTriangleID  Triangle index on the source mesh to read the group value from.
	 * @param DstTriangleID  Triangle index on the destination mesh to write the group value to.
	 */
	void Transfer(const int32 SrcTriangleID, const int32 DstTriangleID) const;

	/** Read-only pointer to the source polygroup attribute; null when the source is the default polygroup of SrcMesh. */
	const FDynamicMeshPolygroupAttribute* SrcAttribute = nullptr;
	/** Source mesh whose triangle groups are read when SrcAttribute is null. */
	const FDynamicMesh3* SrcMesh = nullptr;
	/** Pointer to the destination attribute on the target mesh; populated by GetOrCreateDestAttribute. */
	FDynamicMeshPolygroupAttribute* DstAttribute = nullptr;
	/** Name used to look up or create the destination polygroup layer on the target mesh. */
	FName DstName = NAME_None;
};

/**
 * Proxy that copies a polygroup onto the default polygroup (the triangle groups) of the target mesh.
 * The source is either a named polygroup layer or the default polygroup of the source mesh.
 * Like FPolygroupProxy, values are discrete so the value of the closest source triangle is assigned directly.
 *
 * FDynamicMesh3::SetTriangleGroup updates a mesh-wide group ID counter and is therefore not safe to call from
 * the parallel transfer loop. Transfer only fills a per-triangle buffer, and FinalizeDestAttribute applies it to
 * the target mesh serially once the loop is done. Target triangles that are not matched keep their group.
 *
 * @experimental Available since UE 5.8; the API may change without notice.
 */
struct UE_EXPERIMENTAL(5.8, "Generic attribute transfer is experimental while under active development.") FDefaultPolygroupProxy
{
	/**
	 * Constructs a proxy that reads the given source polygroup layer.
	 *
	 * @param InAttribute  Source layer to read from. Must not be null.
	 */
	explicit FDefaultPolygroupProxy(const FDynamicMeshPolygroupAttribute* InAttribute);

	/**
	 * Constructs a proxy that reads the default polygroup of the given source mesh.
	 *
	 * @param InSrcMesh  Source mesh whose triangle groups are read. Must not be null, must have triangle groups
	 *                   and must outlive the proxy.
	 */
	explicit FDefaultPolygroupProxy(const FDynamicMesh3* InSrcMesh);

	/**
	 * Enables triangle groups on InDstMesh if needed and snapshots the current groups into the transfer buffer.
	 *
	 * @param InDstMesh  Destination mesh to query/modify.
	 * @return true on success.
	 */
	bool GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh);

	/**
	 * Records the group of SrcTriangleID for DstTriangleID in the transfer buffer. Safe to call concurrently
	 * for distinct DstTriangleIDs. Must be called after GetOrCreateDestAttribute.
	 *
	 * @param SrcTriangleID  Triangle index on the source mesh to read the group value from.
	 * @param DstTriangleID  Triangle index on the destination mesh to write the group value to.
	 */
	void Transfer(const int32 SrcTriangleID, const int32 DstTriangleID);

	/**
	 * Writes the transfer buffer to the triangle groups of InDstMesh. Not thread safe; call once the transfer is done.
	 *
	 * @param InDstMesh  The mesh passed to GetOrCreateDestAttribute.
	 */
	void FinalizeDestAttribute(FDynamicMesh3& InDstMesh);

	/** Read-only pointer to the source polygroup layer; null when the source is the default polygroup of SrcMesh. */
	const FDynamicMeshPolygroupAttribute* SrcAttribute = nullptr;
	/** Source mesh whose triangle groups are read when SrcAttribute is null. */
	const FDynamicMesh3* SrcMesh = nullptr;
	/** Per-triangle destination groups, indexed by target triangle ID; populated by GetOrCreateDestAttribute. */
	TArray<int32> DstGroups;
};

/**
 * Proxy that copies a single named triangle-label attribute from source triangles to matching target triangles.
 * Labels are discrete values so no interpolation is performed.
 *
 * @experimental Available since UE 5.8; the API may change without notice.
 */
struct UE_EXPERIMENTAL(5.8, "Generic attribute transfer is experimental while under active development.") FTriangleLabelProxy
{
	/**
	 * Constructs a proxy bound to the given source triangle-label attribute.
	 *
	 * @param InAttribute  Source attribute to read from. Must not be null.
	 * @param InDstName    Name of the triangle-label attribute to write on the destination mesh.
	 */
	FTriangleLabelProxy(const FDynamicMeshTriangleLabelAttribute* InAttribute, const FName InDstName);

	/**
	 * Looks up or creates the named triangle-label attribute on InDstMesh.
	 *
	 * @param InDstMesh  Destination mesh to query/modify.
	 * @return true on success, false if the attribute could not be created.
	 */
	bool GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh);

	/**
	 * Copies the label value from SrcTriangleID on the source attribute to DstTriangleID on the
	 * destination attribute. Must be called after GetOrCreateDestAttribute.
	 *
	 * @param SrcTriangleID  Triangle index on the source mesh to read the label from.
	 * @param DstTriangleID  Triangle index on the destination mesh to write the label to.
	 */
	void Transfer(const int32 SrcTriangleID, const int32 DstTriangleID) const;

	/** Read-only pointer to the source triangle-label attribute. */
	const FDynamicMeshTriangleLabelAttribute* SrcAttribute = nullptr;
	/** Pointer to the destination attribute on the target mesh; populated by GetOrCreateDestAttribute. */
	FDynamicMeshTriangleLabelAttribute* DstAttribute = nullptr;
	/** Name used to look up or create the destination triangle-label attribute on the target mesh. */
	FName DstName = NAME_None;
};

/**
 * Variant holding any per-triangle attribute proxy.
 * FTransferAttributes stores an array of these to dispatch transfers across different attribute types without virtual dispatch.
 */
using FTriangleProxy = TVariant<
	FPolygroupProxy,
	FDefaultPolygroupProxy,
	FTriangleLabelProxy
>;

} // end namespace UE::Geometry
} // end namespace UE
