// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshComponentDebugRendering.h"

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING

#include "StaticMeshResources.h"
#include "SceneManagement.h"

#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "AI/Navigation/NavCollisionBase.h"
#include "MaterialDomain.h" // MD_Surface
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"
#include "RenderUtils.h"
#include "RenderingThread.h"
#include "ShowFlags.h"
#include "SceneView.h"
#include "InstanceDataSceneProxy.h"

static TAutoConsoleVariable<int32> CVarCollisionDebugDrawMaxInstancesPerComponent(
	TEXT("r.CollisionDebugDraw.MaxInstancesPerComponent"),
	4096,
	TEXT("Max # of instances (per-view) drawn by a given mesh component in collision debug draw.\n")
	TEXT("Default: 4096. Values <= 0 disables the limit."),
	ECVF_RenderThreadSafe);

namespace UE::MeshComponentDebugRender::Private
{

constexpr FColor SimpleCollisionColor  = FColor(157, 149, 223, 255);
constexpr FColor ComplexCollisionColor = FColor(0, 255, 255, 255);
constexpr FColor NavCollisionColor     = FColor(118, 84, 255, 255);

// Iterates instances (or single instance for non-instanced proxies), capped per view.
template <typename TFn>
static void ForEachVisibleInstanceCapped(
	const FPrimitiveSceneProxy& Proxy,
	const FInstanceSceneDataBuffers* OptionalInstances,
	TFn&& Body)
{
	if (OptionalInstances == nullptr)
	{
		Body(/*InstanceIndex=*/0, /*InstanceToWorld=*/Proxy.GetLocalToWorld());
		return;
	}

	if (OptionalInstances->IsInstanceDataGPUOnly())
	{
		// GPU-only instance data has no CPU-readable transforms.
		return;
	}

	const int32 NumInstances = OptionalInstances->GetNumInstances();
	if (NumInstances <= 0)
	{
		return;
	}

	const int32 MaxInstances = CVarCollisionDebugDrawMaxInstancesPerComponent.GetValueOnAnyThread();
	const int32 NumToDraw = (MaxInstances > 0) ? FMath::Min(NumInstances, MaxInstances) : NumInstances;

	for (int32 InstanceIndex = 0; InstanceIndex < NumToDraw; ++InstanceIndex)
	{
		if (!OptionalInstances->GetInstanceVisible(InstanceIndex))
		{
			continue;
		}

		Body(InstanceIndex, OptionalInstances->GetInstanceToWorld(InstanceIndex));
	}
}

struct FSimpleDrawSetup
{
	FColoredMaterialRenderProxy* MaterialInstance = nullptr;
	FColor Color = FColor::White;
	bool bDrawSolid = false;

	FSimpleDrawSetup() {}
	FSimpleDrawSetup(const FPrimitiveSceneProxy& Proxy, FMeshElementCollector& Collector, bool bDrawWireFrame)
	{
		Init(Proxy, Collector, bDrawWireFrame);
	}

	void Init(const FPrimitiveSceneProxy& Proxy, FMeshElementCollector& Collector, bool bDrawWireFrame)
	{
		if (bDrawWireFrame)
		{
			Color = GetSelectionColor(SimpleCollisionColor, Proxy.IsSelected(), Proxy.IsHovered()).ToFColor(true);
		}
		else if (AllowDebugViewmodes())
		{
			const FLinearColor LinearColor = Proxy.GetWireframeColor();
			MaterialInstance = &Collector.AllocateOneFrameResource<FColoredMaterialRenderProxy>(
				GEngine->ShadedLevelColorationUnlitMaterial->GetRenderProxy(),
				LinearColor);
			Color = LinearColor.ToFColor(true);
			bDrawSolid = true;
		}
	}
};

} // namespace UE::MeshComponentDebugRender::Private

namespace UE::MeshComponentDebugRender
{

bool IsCollisionView(
	const FPrimitiveSceneProxy& Proxy,
	const FEngineShowFlags& EngineShowFlags,
	ECollisionTraceFlag CollisionTraceFlag,
	const FCollisionResponseContainer& CollisionResponse,
	bool& bOutDrawSimpleCollision,
	bool& bOutDrawComplexCollision)
{
	bOutDrawSimpleCollision = false;
	bOutDrawComplexCollision = false;

	const bool bInCollisionView = EngineShowFlags.CollisionVisibility || EngineShowFlags.CollisionPawn;

	if (bInCollisionView && Proxy.IsCollisionEnabled())
	{
		bool bHasResponse = EngineShowFlags.CollisionPawn       && CollisionResponse.GetResponse(ECC_Pawn)       != ECR_Ignore;
		bHasResponse     |= EngineShowFlags.CollisionVisibility && CollisionResponse.GetResponse(ECC_Visibility) != ECR_Ignore;

		if (bHasResponse)
		{
			bOutDrawComplexCollision = (EngineShowFlags.CollisionVisibility && CollisionTraceFlag != CTF_UseSimpleAsComplex)
				|| (EngineShowFlags.CollisionPawn && CollisionTraceFlag == CTF_UseComplexAsSimple);
			bOutDrawSimpleCollision  = (EngineShowFlags.CollisionPawn && CollisionTraceFlag != CTF_UseComplexAsSimple)
				|| (EngineShowFlags.CollisionVisibility && CollisionTraceFlag == CTF_UseSimpleAsComplex);
		}
	}

	return bInCollisionView;
}

bool BuildCollisionMeshElement(const FCollisionMeshElementBuildContext& Ctx, FMeshBatch& OutMeshBatch)
{
	check(Ctx.LOD && Ctx.VFs);

	const FStaticMeshSection& Section = Ctx.LOD->Sections[Ctx.SectionIndex];
	if (Section.NumTriangles == 0)
	{
		return false;
	}

	OutMeshBatch.Type 					= PT_TriangleList;
	OutMeshBatch.LODIndex				= Ctx.LODIndex;
	OutMeshBatch.VisualizeLODIndex		= Ctx.LODIndex;
	OutMeshBatch.VisualizeHLODIndex		= Ctx.HierarchicalLODIndex;
	OutMeshBatch.ReverseCulling			= Ctx.bReverseCulling;
	OutMeshBatch.CastShadow				= false;
	OutMeshBatch.DepthPriorityGroup		= (ESceneDepthPriorityGroup)Ctx.DepthPriorityGroup;
	OutMeshBatch.LCI					= Ctx.LCI;
	OutMeshBatch.MaterialRenderProxy	= Ctx.MaterialRenderProxy;

	FMeshBatchElement& OutMeshBatchElement = OutMeshBatch.Elements[0];

	OutMeshBatchElement.IndexBuffer				= &Ctx.LOD->IndexBuffer;
	OutMeshBatchElement.FirstIndex				= Section.FirstIndex;
	OutMeshBatchElement.NumPrimitives 			= Section.NumTriangles;
	OutMeshBatchElement.MinVertexIndex			= Section.MinVertexIndex;
	OutMeshBatchElement.MaxVertexIndex			= Section.MaxVertexIndex;
	OutMeshBatchElement.VisualizeElementIndex	= Ctx.SectionIndex;

	if (Ctx.OverrideColorVertexBuffer)
	{
		OutMeshBatch.VertexFactory = &Ctx.VFs->VertexFactoryOverrideColorVertexBuffer;
		OutMeshBatchElement.VertexFactoryUserData = Ctx.OverrideColorVFUniformBuffer;
	}
	else
	{
		OutMeshBatch.VertexFactory = &Ctx.VFs->VertexFactory;
		OutMeshBatchElement.VertexFactoryUserData = Ctx.VFs->VertexFactory.GetUniformBuffer();
	}

	return true;
}

void DrawStaticMeshCollision(const FStaticMeshCollisionContext& Ctx, FGetCollisionMeshElementFn GetCollisionMeshElement)
{
	using namespace Private;

	check(Ctx.Proxy && Ctx.Views && Ctx.ViewFamily && Ctx.Collector);

	const FPrimitiveSceneProxy& Proxy = *Ctx.Proxy;
	const TArray<const FSceneView*>& Views = *Ctx.Views;
	const FSceneViewFamily& ViewFamily = *Ctx.ViewFamily;
	FMeshElementCollector& Collector = *Ctx.Collector;
	const FEngineShowFlags& EngineShowFlags = ViewFamily.EngineShowFlags;

	const bool bProxyIsSelected = Proxy.IsSelected();
	const bool bIsHovered = Proxy.IsHovered();
	const bool bOwnerless = (Proxy.GetOwnerName() == NAME_None);
	const bool bAlwaysHasVelocity = Proxy.AlwaysHasVelocity();

	bool bDrawComplexWireframeCollision = (EngineShowFlags.Collision && Proxy.IsCollisionEnabled() && Ctx.CollisionTraceFlag == CTF_UseComplexAsSimple);
	bDrawComplexWireframeCollision |= (Ctx.bDrawMeshCollisionIfComplex && Ctx.CollisionTraceFlag != CTF_UseSimpleAsComplex);
	bDrawComplexWireframeCollision |= (Ctx.bDrawMeshCollisionIfSimple  && Ctx.CollisionTraceFlag == CTF_UseComplexAsSimple);

	const bool bDrawComplex = bDrawComplexWireframeCollision || (Ctx.bInCollisionView && Ctx.bDrawComplexCollision);
	const bool bDrawSimpleWireframeCollision = (EngineShowFlags.Collision && Proxy.IsCollisionEnabled() && Ctx.CollisionTraceFlag != CTF_UseComplexAsSimple);
	const bool bDrawSimple = (Ctx.bDrawSimpleCollision || bDrawSimpleWireframeCollision) && Ctx.BodySetup != nullptr;

	const FInstanceSceneDataBuffers* OptionalInstances = Proxy.GetInstanceSceneDataBuffers();

	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		if ((Ctx.VisibilityMap & (1u << ViewIndex)) == 0)
		{
			continue;
		}

		// Complex collision: drawn once per view; per-instance data is carried by the mesh batches.
		if (bDrawComplex && AllowDebugViewmodes() && Ctx.RenderData != nullptr && Ctx.RenderData->LODResources.Num() > 0)
		{
			const int32 DrawLOD = FMath::Clamp(Ctx.LODForCollision, 0, Ctx.RenderData->LODResources.Num() - 1);
			const FStaticMeshLODResources& LODModel = Ctx.RenderData->LODResources[DrawLOD];

			UMaterial* MaterialToUse = UMaterial::GetDefaultMaterial(MD_Surface);
			FLinearColor DrawCollisionColor = Proxy.GetWireframeColor();
			if (Ctx.bInCollisionView)
			{
				MaterialToUse = GEngine->ShadedLevelColorationUnlitMaterial;
			}
			else
			{
				MaterialToUse = GEngine->WireframeMaterial;
				DrawCollisionColor = (Ctx.CollisionTraceFlag == CTF_UseComplexAsSimple) ? SimpleCollisionColor : ComplexCollisionColor;
			}

			const bool bComplexPerInstance = Ctx.bComplexCollisionIteratesInstances
				&& OptionalInstances != nullptr
				&& !OptionalInstances->IsInstanceDataGPUOnly();

			for (int32 SectionIndex = 0; SectionIndex < LODModel.Sections.Num(); ++SectionIndex)
			{
				if (!LODModel.Sections[SectionIndex].bEnableCollision)
				{
					continue;
				}

				FColoredMaterialRenderProxy* CollisionMaterialInstance = new FColoredMaterialRenderProxy(MaterialToUse->GetRenderProxy(), DrawCollisionColor);
				Collector.RegisterOneFrameMaterialProxy(CollisionMaterialInstance);

				if (bComplexPerInstance)
				{
					// Per-instance emission. The proxy's mesh-batch fallback path has no instance
					// vertex factory (Nanite ISM case), so we override PrimitiveUniformBufferResource
					// with each instance's transform and emit one batch per visible instance, capped
					// by r.CollisionDebugDraw.MaxInstancesPerComponent.
					ForEachVisibleInstanceCapped(Proxy, OptionalInstances,
						[&](int32 InstanceIndex, const FMatrix& InstanceToWorld)
						{
							FMeshBatch& CollisionElement = Collector.AllocateMesh();
							if (GetCollisionMeshElement(DrawLOD, SectionIndex, CollisionMaterialInstance, CollisionElement))
							{
								FDynamicPrimitiveUniformBuffer& InstanceUB = Collector.AllocateOneFrameResource<FDynamicPrimitiveUniformBuffer>();
								InstanceUB.Set(
									Collector.GetRHICommandList(),
									InstanceToWorld,
									/*PreviousLocalToWorld=*/InstanceToWorld,
									/*WorldBounds=*/Proxy.GetBounds(),
									/*LocalBounds=*/Proxy.GetLocalBounds(),
									/*bReceivesDecals=*/false,
									/*bHasPrecomputedVolumetricLightmap=*/false,
									/*bAlwaysHasVelocity=*/Proxy.AlwaysHasVelocity());
								CollisionElement.Elements[0].PrimitiveUniformBufferResource = &InstanceUB.UniformBuffer;
								Collector.AddMesh(ViewIndex, CollisionElement);
								INC_DWORD_STAT_BY(STAT_StaticMeshTriangles, CollisionElement.GetNumPrimitives());
							}
						});
				}
				else
				{
					const int32 NumBatches = FMath::Max(1, Ctx.NumMeshBatchesForComplex);
					for (int32 BatchIndex = 0; BatchIndex < NumBatches; ++BatchIndex)
					{
						FMeshBatch& CollisionElement = Collector.AllocateMesh();
						if (GetCollisionMeshElement(DrawLOD, SectionIndex, CollisionMaterialInstance, CollisionElement))
						{
							Collector.AddMesh(ViewIndex, CollisionElement);
							INC_DWORD_STAT_BY(STAT_StaticMeshTriangles, CollisionElement.GetNumPrimitives());
						}
					}
				}
			}
		}

		// Simple collision
		if (bDrawSimple && AllowDebugViewmodes())
		{
			const Private::FSimpleDrawSetup Setup(Proxy, Collector, bDrawSimpleWireframeCollision);
			ForEachVisibleInstanceCapped(Proxy, OptionalInstances,
				[&](int32 InstanceIndex, const FMatrix& InstanceToWorld)
				{
					if (FMath::Abs(InstanceToWorld.Determinant()) < UE_SMALL_NUMBER)
					{
						// Zero-scale would assert inside FTransform.
						return;
					}

					const FTransform GeomTransform(InstanceToWorld);
					const bool bPerHullColor = Setup.bDrawSolid ? false : bOwnerless;

					Ctx.BodySetup->AggGeom.GetAggGeom(
						GeomTransform,
						Setup.Color,
						Setup.MaterialInstance,
						bPerHullColor,
						Setup.bDrawSolid,
						bAlwaysHasVelocity,
						ViewIndex,
						Collector);

					if (Ctx.StaticMesh && Ctx.StaticMesh->GetNavCollision() && Ctx.StaticMesh->GetNavCollision()->IsDynamicObstacle())
					{
						const FColor NavSelectedColor = GetSelectionColor(NavCollisionColor, bProxyIsSelected, bIsHovered).ToFColor(true);
						Ctx.StaticMesh->GetNavCollision()->DrawSimpleGeom(Collector.GetPDI(ViewIndex), GeomTransform, NavSelectedColor);
					}
				});
		}
	}
}

void DrawInstancedSkinnedMeshCollision(
	const FPrimitiveSceneProxy& Proxy,
	const TArray<const FSceneView*>& Views,
	const FSceneViewFamily& ViewFamily,
	uint32 VisibilityMap,
	FMeshElementCollector& Collector,
	const FKAggregateGeom& MergedAggGeom,
	ECollisionTraceFlag CollisionTraceFlag,
	const FCollisionResponseContainer& CollisionResponse)
{
	using namespace Private;

	const FInstanceSceneDataBuffers* Instances = Proxy.GetInstanceSceneDataBuffers();
	if (Instances == nullptr)
	{
		return;
	}

	const FEngineShowFlags& EngineShowFlags = ViewFamily.EngineShowFlags;

	bool bDrawSimpleCollision = false;
	bool bDrawComplexCollision = false;
	const bool bInCollisionView = IsCollisionView(Proxy, EngineShowFlags, CollisionTraceFlag, CollisionResponse, bDrawSimpleCollision, bDrawComplexCollision);

	const bool bDrawWireframe = (EngineShowFlags.Collision && Proxy.IsCollisionEnabled() && CollisionTraceFlag != CTF_UseComplexAsSimple);

	if (!bDrawWireframe && !(bInCollisionView && bDrawSimpleCollision))
	{
		return;
	}

	const bool bAlwaysHasVelocity = Proxy.AlwaysHasVelocity();
	const bool bOwnerless = (Proxy.GetOwnerName() == NAME_None);
	const bool bProxyIsSelected = Proxy.IsSelected();
	const bool bIsHovered = Proxy.IsHovered();

	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		if ((VisibilityMap & (1u << ViewIndex)) == 0 || !AllowDebugViewmodes())
		{
			continue;
		}

		const FSimpleDrawSetup Setup(Proxy, Collector, bDrawWireframe);
		ForEachVisibleInstanceCapped(Proxy, Instances,
			[&](int32 InstanceIndex, const FMatrix& InstanceToWorld)
			{
				if (FMath::Abs(InstanceToWorld.Determinant()) < UE_SMALL_NUMBER)
				{
					return;
				}

				const FTransform InstanceWorldTransform(InstanceToWorld);

				if (Setup.bDrawSolid)
				{
					MergedAggGeom.GetAggGeom(
						InstanceWorldTransform,
						Setup.Color,
						Setup.MaterialInstance,
						/*bPerHullColor=*/false,
						/*bDrawSolid=*/true,
						bAlwaysHasVelocity,
						ViewIndex,
						Collector);
				}
				else
				{
					MergedAggGeom.GetAggGeom(
						InstanceWorldTransform,
						Setup.Color,
						/*MatInst=*/nullptr,
						/*bPerHullColor=*/bOwnerless,
						/*bDrawSolid=*/false,
						bAlwaysHasVelocity,
						ViewIndex,
						Collector);
				}
			});
	}
}

FSkinnedMeshDebugCollisionData BuildSkinnedMeshDebugCollisionData(
	const UPhysicsAsset* PhysicsAsset,
	const FReferenceSkeleton& RefSkeleton)
{
	FSkinnedMeshDebugCollisionData CollisionData;
	if (PhysicsAsset == nullptr)
	{
		return CollisionData;
	}

	CollisionData.Bodies.Reserve(PhysicsAsset->SkeletalBodySetups.Num());
	for (int32 BodyIndex = 0; BodyIndex < PhysicsAsset->SkeletalBodySetups.Num(); ++BodyIndex)
	{
		const USkeletalBodySetup* SkelBodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
		if (SkelBodySetup == nullptr)
		{
			continue;
		}

		const int32 BoneIndex = RefSkeleton.FindBoneIndex(SkelBodySetup->BoneName);
		if (BoneIndex == INDEX_NONE)
		{
			continue;
		}

		FSkinnedDebugBody& Body = CollisionData.Bodies.AddDefaulted_GetRef();
		Body.BoneIndex = BoneIndex;
		Body.BoneName  = SkelBodySetup->BoneName;
		Body.AggGeom   = SkelBodySetup->AggGeom;
		// Deterministic, stable across editor sessions; matched-up bones across assets share a color.
		Body.DrawColor = FColor::MakeRandomSeededColor(GetTypeHash(SkelBodySetup->BoneName));
	}

	CollisionData.Constraints.Reserve(PhysicsAsset->ConstraintSetup.Num());
	for (const UPhysicsConstraintTemplate* ConstraintTemplate : PhysicsAsset->ConstraintSetup)
	{
		if (ConstraintTemplate == nullptr)
		{
			continue;
		}

		const FConstraintInstance& DefaultInstance = ConstraintTemplate->DefaultInstance;

		FSkinnedDebugConstraint& Constraint = CollisionData.Constraints.AddDefaulted_GetRef();
		Constraint.BoneIndex1 = RefSkeleton.FindBoneIndex(DefaultInstance.ConstraintBone1);
		Constraint.BoneIndex2 = RefSkeleton.FindBoneIndex(DefaultInstance.ConstraintBone2);
		Constraint.Instance   = DefaultInstance;
	}

	return CollisionData;
}

void DrawSkinnedMeshCollision(const FSkinnedMeshCollisionDrawParams& Params)
{
	check(Params.Proxy && Params.Views && Params.ViewFamily && Params.Collector && Params.CollisionData);

	const FSkinnedMeshDebugCollisionData& CollisionData = *Params.CollisionData;
	if (!CollisionData.IsValid())
	{
		return;
	}

	const TConstArrayView<FTransform>& BoneSpaceBases = Params.ComponentSpaceTransforms;
	if (BoneSpaceBases.Num() == 0)
	{
		return;
	}

	const FTransform LocalToWorldTransform(Params.Proxy->GetLocalToWorld());
	FMatrix LocalToWorldMtx = LocalToWorldTransform.ToMatrixWithScale();
	const FVector TotalScale = FVector(LocalToWorldMtx.ExtractScaling());
	if (TotalScale.IsNearlyZero())
	{
		return;
	}

	const FEngineShowFlags& EngineShowFlags = Params.ViewFamily->EngineShowFlags;

	const auto GetSkelBoneTransform = [&](int32 BoneIndex) -> FTransform
	{
		if (BoneIndex == INDEX_NONE || BoneIndex >= BoneSpaceBases.Num())
		{
			return LocalToWorldTransform;
		}
		return BoneSpaceBases[BoneIndex] * LocalToWorldTransform;
	};

	const bool bDrawBodies = Params.bDrawCollisionWireframe || (Params.bInCollisionView && Params.bDrawSimpleCollision);
	
	// For static meshes, in a collision view mode draw solid, flip to wireframe when collision show flag is on.
	// Solid uses the proxy's wireframe color uniformly across bodies, wireframe uses each body's seeded DrawColor
	// so bodies stay distinct.
	Private::FSimpleDrawSetup Setup;
	if (bDrawBodies)
	{
		Setup.Init(*Params.Proxy, *Params.Collector, Params.bDrawCollisionWireframe);
	}

	for (int32 ViewIndex = 0; ViewIndex < Params.Views->Num(); ++ViewIndex)
	{
		if ((Params.VisibilityMap & (1u << ViewIndex)) == 0)
		{
			continue;
		}

		if (bDrawBodies)
		{
			for (const FSkinnedDebugBody& Body : CollisionData.Bodies)
			{
				const FTransform BoneTransform = GetSkelBoneTransform(Body.BoneIndex);
				Body.AggGeom.GetAggGeom(
					BoneTransform,
					Setup.bDrawSolid ? Setup.Color : Body.DrawColor,
					Setup.MaterialInstance,
					/*bPerHullColor=*/false,
					/*bDrawSolid=*/Setup.bDrawSolid,
					/*bAlwaysHasVelocity=*/true,
					ViewIndex,
					*Params.Collector);
			}
		}

		if (EngineShowFlags.Constraints)
		{
			for (const FSkinnedDebugConstraint& Constraint : CollisionData.Constraints)
			{
				FTransform Con1Frame = FTransform::Identity;
				if (Constraint.BoneIndex1 != INDEX_NONE && Constraint.BoneIndex1 < BoneSpaceBases.Num())
				{
					FTransform Body1TM = GetSkelBoneTransform(Constraint.BoneIndex1);
					Body1TM.RemoveScaling();
					Con1Frame = Constraint.Instance.GetRefFrame(EConstraintFrame::Frame1) * Body1TM;
				}

				FTransform Con2Frame = FTransform::Identity;
				if (Constraint.BoneIndex2 != INDEX_NONE && Constraint.BoneIndex2 < BoneSpaceBases.Num())
				{
					FTransform Body2TM = GetSkelBoneTransform(Constraint.BoneIndex2);
					Body2TM.RemoveScaling();
					Con2Frame = Constraint.Instance.GetRefFrame(EConstraintFrame::Frame2) * Body2TM;
				}

				Constraint.Instance.DrawConstraint(
					ViewIndex,
					*Params.Collector,
					/*Scale=*/TotalScale.X,
					/*LimitDrawScale=*/1.f,
					/*bDrawLimits=*/true,
					/*bDrawSelected=*/true,
					Con1Frame,
					Con2Frame,
					/*bServerFrame=*/false,
					/*bInPIE=*/false);
			}
		}
	}
}

} // namespace UE::MeshComponentDebugRender

#endif // ENABLE_MESH_COMPONENT_DEBUG_RENDERING
