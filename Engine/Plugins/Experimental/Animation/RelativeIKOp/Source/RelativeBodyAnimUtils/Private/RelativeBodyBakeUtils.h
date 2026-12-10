// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "BoneWeights.h"
#include "Containers/Array.h"
#include "Math/Matrix.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "MeshDescription.h"
#include "Spatial/MeshAABBTree3.h"
#include "Templates/UniquePtr.h"
#include "MeshAdapter.h"
#include "UObject/NameTypes.h"

#include "RelativeBodyAnimAttributes.h"


class UAnimSequence;
class UPhysicsAsset;
class USkeletalMesh;
class URelativeBodyBakeAnimNotify;
class URelativePropsBakeAnimNotify;
struct FPropsInfo;

// Contact query result. Both points are in world space.
struct FContactResult
{
	FVector Point1 = FVector::ZeroVector;
	FVector Point2 = FVector::ZeroVector;
	bool bFound = false;
};

// Per graph nodes. Mesh + AABB tree for surface queries. Verts/Tris own storage; Adapter is a
// zero-copy view onto them; Tree binds to Adapter. Copy and move are deleted because
// Adapter/Tree hold pointers into this struct's own members — relocating the struct would
// silently dangle them. Construct in place, then call Init() to populate.
struct FMeshTreeHelper
{
	using FMeshAdapterType = UE::Geometry::TIndexVectorMeshArrayAdapter<FIntVector, double, FVector>;
	using FMeshTreeType = UE::Geometry::TMeshAABBTree3<FMeshAdapterType>;
	
	// Copied from body part or prop
	TArray<FVector> Verts;
	// Copied from body or prop
	TArray<FIntVector> Tris;
	// Simple mesh adapter for using aabbtree for tri-tri min distance queries 
	FMeshAdapterType MeshAdapter;
	// AABB Tree for distance queries
	FMeshTreeType MeshTree;

	FMeshTreeHelper() = default;
	FMeshTreeHelper(const FMeshTreeHelper&) = delete;
	FMeshTreeHelper(FMeshTreeHelper&&) = delete;
	FMeshTreeHelper& operator=(const FMeshTreeHelper&) = delete;
	FMeshTreeHelper& operator=(FMeshTreeHelper&&) = delete;

	// Init from raw arrays. RefVerts are positions in the per-vert local frame the
	// sampler will work in (attach-bone-local for props). Tris are local indices into RefVerts.
	void Init(const TArray<FVector>& InRefVerts, const TArray<FIntVector>& InTris);

	// Replace vert positions and rebuild the tree. Triangle topology unchanged.
	void UpdateVerts(const TArray<FVector>& NewVerts);
};

// One entry in the per-bake indexed table of anim pose sources
struct FBakeAnimSource
{
	TObjectPtr<USkeletalMesh> SkeletalMesh = nullptr;
	TObjectPtr<UAnimSequence> AnimSequence = nullptr;
	float StartTime = 0.f;
	bool bLooping = true;
};

// Per-Node bake-only mesh / skinning payload. Parallel to FBakeData::Graph.Nodes.
struct FBakeNodeMeshSource
{
	// Index into FBakeData::AnimSources, or INDEX_NONE for nodes that don't pose eval (static props)
	int32 AnimSourceIdx = INDEX_NONE;
	// Bind-pose vert positions, empty for plane verts
	TArray<FVector3f> RefVerts;
	// Tri mesh connectivity in (index into RefVerts)
	TArray<FIntVector> Tris;
	// Per-vert skin influences, parallel to RefVerts. BoneIndex on each FBoneWeight indexes
	// into AnimSources[AnimSourceIdx].SkeletalMesh's RefSkeleton
	TArray<TArray<UE::AnimationCore::FBoneWeight>> SkinWeights;
};

// Primary data for baking frame info
struct FBakeData
{
	// TODO: Write directly to anim attrib (frame 0, static)
	// Static pair graph graph data
	FRelativeIKGraphInfo AttributeGraph;
	// Bake-only side data, parallel to Graph.Nodes (1:1, same indexing).
	TArray<FBakeNodeMeshSource> BakeMeshData;
	// Indexed table of pose sources. AnimSources[0] is the character anim seq
	TArray<FBakeAnimSource> BakeAnimSources;
	// Per-nodes set if floor edge should be created at end
	TArray<bool> BakeFloorEdge;
	// TODO: Can probably remove this once we move to anim attribs
	// Count of body-body edges (after that count only body-prop/floor-prop edges)
	int32 BodyEdgeCount = 0;
};

// Per-bake sampling output. Separate from FBakeData so the durable artefact (graph + side
// data) and the volatile output (samples) have distinct lifetimes.
struct FBakeSampleData
{
	TArray<FRelativeIKFrameData> PairSamples;
	TArray<float> SampleTimes;
};

struct FRelativeBodyBakeUtils
{
	// Emit body nodes/edge plus per-prop nodes and prop-body edges
	static void BuildBakeData(
		FBakeData& OutBakeData,
		USkeletalMesh* SkelMesh,
		UPhysicsAsset* PhysAsset,
		UAnimSequence* InAnimation,
		const TArray<FName>& DomainBodyNames,
		const TArray<FName>& ContactBodyNames,
		const TArray<FPropsInfo>& PropsData,
		bool bAddFloorPlane);

	// Transform a world-space contact point to unit-body space for the given nodes
	static FVector ToUnitBodySpace(
		const FVector& WorldContactPoint,
		int32 GraphNodeIdx,
		const FBakeData& BakeData,
		const FTransform& BoneWorldTfm);

	// Write body-body edges [0, BodyEdgeCount) to notify.
	static void WriteBodyNotify(
		URelativeBodyBakeAnimNotify* Notify,
		const FBakeData& BakeData,
		const FBakeSampleData& SampleData);

	// Write prop-body edges [BodyEdgeCount, end) to notify.
	static void WritePropsNotify(
		URelativePropsBakeAnimNotify* Notify,
		const FBakeData& Data,
		const FBakeSampleData& Sampled);

	// Build per-bone RefToPose skin matrices (InvBindPose x WorldBoneTfm) always use LOD 0
	static void BuildSkinMatrices(
		TArray<FMatrix44f>& OutRefToPose,
		const USkeletalMesh* Mesh,
		const TArray<FTransform>& BoneWorldTfms);

	// Run the full per-frame sampling loop
	static void SampleFramePairVerts(
		FBakeSampleData& OutSampleData,
		const FBakeData& BakeData,
		int32 SampleRate,
		float ContactThreshold);
};
