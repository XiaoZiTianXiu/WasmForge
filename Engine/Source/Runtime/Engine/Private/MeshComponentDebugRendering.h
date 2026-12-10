// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MeshComponentDebugRenderingDefines.h"

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Engine/CollisionProfile.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PrimitiveSceneProxy.h" // FDebugMassData lives on FPrimitiveSceneProxy
#include "Templates/Function.h"

class FMaterialRenderProxy;
class FMeshElementCollector;
class FPrimitiveSceneProxy;
class FSceneView;
class FSceneViewFamily;
class FLightCacheInterface;
class UBodySetup;
class UStaticMesh;
class UPhysicsAsset;
class FStaticMeshRenderData;
class FColorVertexBuffer;
class FRHIUniformBuffer;
struct FEngineShowFlags;
struct FMeshBatch;
struct FReferenceSkeleton;
struct FStaticMeshLODResources;
struct FStaticMeshVertexFactories;

namespace UE::MeshComponentDebugRender
{

/** Resolves whether collision view-mode draws apply, given the component's trace flag and response. */
bool IsCollisionView(
	const FPrimitiveSceneProxy& Proxy,
	const FEngineShowFlags& EngineShowFlags,
	ECollisionTraceFlag CollisionTraceFlag,
	const FCollisionResponseContainer& CollisionResponse,
	bool& bOutDrawSimpleCollision,
	bool& bOutDrawComplexCollision);

// Static mesh collision draw.

using FGetCollisionMeshElementFn = TFunctionRef<bool(int32 LODIndex, int32 SectionIndex, FMaterialRenderProxy* MaterialProxy, FMeshBatch& OutMesh)>;

/**
 * Common context used to build a collision-draw FMeshBatch from a static-mesh-family proxy.
 * Both FStaticMeshSceneProxy::GetCollisionMeshElement and Nanite::FSceneProxy::GetCollisionMeshElement
 * fill one of these and call BuildCollisionMeshElement; the only proxy-specific work left is the
 * screen-size step (SM uses SetMeshElementScreenSize; Nanite has inline ForcedLodModel handling).
 */
struct FCollisionMeshElementBuildContext
{
	const FStaticMeshLODResources*    LOD = nullptr;
	const FStaticMeshVertexFactories* VFs = nullptr;
	const FColorVertexBuffer*         OverrideColorVertexBuffer = nullptr;
	FRHIUniformBuffer*                OverrideColorVFUniformBuffer = nullptr;
	const FLightCacheInterface*       LCI = nullptr;
	int32                             LODIndex = 0;
	int32                             SectionIndex = 0;
	uint8                             DepthPriorityGroup = 0;
	uint8                             HierarchicalLODIndex = 0;
	bool                              bReverseCulling = false;
	const FMaterialRenderProxy*       MaterialRenderProxy = nullptr;
};

/**
 * Fills the supplied FMeshBatch from the context, returning false if the section is empty.
 * The caller is responsible for applying any proxy-specific screen-size step afterwards.
 */
bool BuildCollisionMeshElement(
	const FCollisionMeshElementBuildContext& Ctx,
	FMeshBatch& OutMeshBatch);

struct FStaticMeshCollisionContext
{
	const FPrimitiveSceneProxy*       Proxy = nullptr;
	const TArray<const FSceneView*>*  Views = nullptr;
	const FSceneViewFamily*           ViewFamily = nullptr;
	uint32                            VisibilityMap = 0;
	FMeshElementCollector*            Collector = nullptr;

	const UStaticMesh*           StaticMesh = nullptr;
	const FStaticMeshRenderData* RenderData = nullptr;
	UBodySetup*                  BodySetup = nullptr;
	ECollisionTraceFlag          CollisionTraceFlag = CTF_UseDefault;
	int32                        LODForCollision = 0;
	int32                        NumMeshBatchesForComplex = 1;

	bool bInCollisionView          = false;
	bool bDrawSimpleCollision      = false;
	bool bDrawComplexCollision     = false;
	bool bDrawMeshCollisionIfComplex = false;
	bool bDrawMeshCollisionIfSimple  = false;

	// When true and the proxy's instance buffers have CPU-readable transforms, the complex-collision
	// draw emits one mesh batch per visible instance with PrimitiveUniformBufferResource overridden
	// to that instance's transform. Used by Nanite ISM, whose mesh-batch fallback path has no
	// instance vertex factory; non-Nanite ISM leaves this false and relies on hardware
	// instancing via FInstancedStaticMeshSceneProxy::GetCollisionMeshElement.
	bool bComplexCollisionIteratesInstances = false;
};

/**
 * Emits collision draws (complex + simple) for a static-mesh-family proxy. The TFunctionRef
 * hook is invoked synchronously and only needs to outlive the call. Callers handle their own
 * bounds / mass-properties rendering since those needs differ between proxy variants.
 */
void DrawStaticMeshCollision(
	const FStaticMeshCollisionContext& Ctx,
	FGetCollisionMeshElementFn GetCollisionMeshElement);

// Instanced skinned-mesh collision draw.

void DrawInstancedSkinnedMeshCollision(
	const FPrimitiveSceneProxy& Proxy,
	const TArray<const FSceneView*>& Views,
	const FSceneViewFamily& ViewFamily,
	uint32 VisibilityMap,
	FMeshElementCollector& Collector,
	const FKAggregateGeom& MergedAggGeom,
	ECollisionTraceFlag CollisionTraceFlag,
	const FCollisionResponseContainer& CollisionResponse);

// Skinned mesh physics debug draw.

/** Thread-safe snapshot of a single physics asset body. */
struct FSkinnedDebugBody
{
	int32           BoneIndex = INDEX_NONE;
	FName           BoneName;
	FColor          DrawColor = FColor::White;
	FKAggregateGeom AggGeom;
};

/** Thread-safe snapshot of a single physics asset constraint. */
struct FSkinnedDebugConstraint
{
	int32 BoneIndex1 = INDEX_NONE;
	int32 BoneIndex2 = INDEX_NONE;
	FConstraintInstance Instance;
};

/** Thread-safe snapshot of debug-rendered physics-asset data for a skinned mesh component. */
struct FSkinnedMeshDebugCollisionData
{
	TArray<FSkinnedDebugBody>       Bodies;
	TArray<FSkinnedDebugConstraint> Constraints;

	bool IsValid() const { return Bodies.Num() > 0 || Constraints.Num() > 0; }
	void Reset() { Bodies.Reset(); Constraints.Reset(); }
};

/** Builds a thread-safe snapshot of a UPhysicsAsset. Bodies with unresolved bone names are skipped. */
FSkinnedMeshDebugCollisionData BuildSkinnedMeshDebugCollisionData(
	const UPhysicsAsset* PhysicsAsset,
	const FReferenceSkeleton& RefSkeleton);

struct FSkinnedMeshCollisionDrawParams
{
	const FPrimitiveSceneProxy*      Proxy = nullptr;
	const TArray<const FSceneView*>* Views = nullptr;
	const FSceneViewFamily*          ViewFamily = nullptr;
	uint32                           VisibilityMap = 0;
	FMeshElementCollector*           Collector = nullptr;

	const FSkinnedMeshDebugCollisionData* CollisionData = nullptr;
	TConstArrayView<FTransform> ComponentSpaceTransforms;

	bool bInCollisionView      = false;
	bool bDrawSimpleCollision  = false;
	bool bDrawCollisionWireframe = false;
};

/** Draws physics-asset bodies (per-bone posed) and constraints from the supplied snapshot. */
void DrawSkinnedMeshCollision(const FSkinnedMeshCollisionDrawParams& Params);

} // namespace UE::MeshComponentDebugRender

#endif // ENABLE_MESH_COMPONENT_DEBUG_RENDERING
