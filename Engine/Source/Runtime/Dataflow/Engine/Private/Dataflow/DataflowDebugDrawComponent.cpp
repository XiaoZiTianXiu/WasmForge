// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowDebugDrawComponent.h"
#include "DynamicMeshBuilder.h"
#include "Engine/Engine.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshElementCollector.h"
#include "PrimitiveDrawInterface.h"
#include "Dataflow/DataflowDebugDraw.h"
#include "Dataflow/DataflowDebugDrawObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowDebugDrawComponent)

void FDataflowDebugDrawData::ComputeBounds()
{
	Bounds = FBox(ForceInit);

	for (const FDebugRenderSceneProxy::FDebugLine& Line : Lines)
	{
		Bounds += Line.Start;
		Bounds += Line.End;
	}
	for (const FDebugRenderSceneProxy::FDebugBox& Box : Boxes)
	{
		Bounds += Box.Box.TransformBy(Box.Transform).ExpandBy(Box.Thickness);
	}
	for (const FDebugRenderSceneProxy::FSphere& Sphere : Spheres)
	{
		Bounds += FBox::BuildAABB(Sphere.Location, FVector(Sphere.Radius));
	}
	for (const FDebugRenderSceneProxy::FCapsule& Capsule : Capsules)
	{
		Bounds += FBox::BuildAABB(Capsule.Base, FVector(FMath::Max(Capsule.Radius, Capsule.HalfHeight)));
	}
	for (const FDebugRenderSceneProxy::FMesh& Mesh : Meshes)
	{
		Bounds += Mesh.Box;
	}
	for (const FDebugRenderSceneProxy::FText3d& Text : Texts)
	{
		Bounds += FBox::BuildAABB(Text.Location, FVector(100.0));
	}
	for (const FDebugPoint& Point : Points)
	{
		Bounds += Point.Position;
	}
	for (const TRefCountPtr<IDataflowDebugDrawObject>& Object : Objects)
	{
		if (Object.IsValid() && Object->IsA(FDataflowDebugDrawBaseObject::StaticType()))
		{
			Bounds += static_cast<FDataflowDebugDrawBaseObject*>(Object.GetReference())->ComputeBoundingBox();
		}
	}
}

void UDataflowDebugDrawComponent::SetDebugDrawData(FDataflowDebugDrawDataRef InDebugDrawData)
{
	DebugDrawData = MoveTemp(InDebugDrawData);
	UpdateBounds();
	MarkRenderStateDirty();
}

FDebugRenderSceneProxy* UDataflowDebugDrawComponent::CreateDebugSceneProxy()
{
	if (!DebugDrawData.IsValid())
	{
		DebugDrawData = MakeShared<FDataflowDebugDrawData>();
	}
	return new FDataflowDebugRenderSceneProxy(this, DebugDrawData.ToSharedRef());
}

FBoxSphereBounds UDataflowDebugDrawComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	FBoxSphereBounds::Builder BoundsBuilder;

	BoundsBuilder += LocalToWorld.GetLocation();

	if (DebugDrawData.IsValid() && DebugDrawData->Bounds.IsValid)
	{
		BoundsBuilder += DebugDrawData->Bounds;
	}

	FBoxSphereBounds ReturnBounds(BoundsBuilder);
	ReturnBounds = ReturnBounds.ExpandBy(5);
	return ReturnBounds;

}


FDataflowDebugRenderSceneProxy::FDataflowDebugRenderSceneProxy(const UPrimitiveComponent* InComponent, FDataflowDebugDrawDataRef InDebugDrawData)
	: FDebugRenderSceneProxy(InComponent)
	, DebugDrawData(MoveTemp(InDebugDrawData))
{
	DrawAlpha = 1;		// uint Alpha values below this are not rendered (default is 100 but we want to allow more translucency)

	// Texts are drawn on the game thread by the component's FDebugDrawDelegateHelper, which only collects them from the proxy
	Texts = DebugDrawData->Texts;
}


FPrimitiveViewRelevance FDataflowDebugRenderSceneProxy::GetViewRelevance(const FSceneView* View) const
{
	FPrimitiveViewRelevance Result;
	Result.bDrawRelevance = IsShown(View);
	Result.bDynamicRelevance = true;
	// ideally the TranslucencyRelevance should be filled out by the material, here we do it conservative
	Result.bSeparateTranslucency = Result.bNormalTranslucency = true;
	return Result;
}

void FDataflowDebugRenderSceneProxy::GetDynamicMeshElementsForView(const FSceneView* View, const int32 ViewIndex, const FSceneViewFamily& ViewFamily, const uint32 VisibilityMap, FMeshElementCollector& Collector, FMaterialCache& DefaultMaterialCache, FMaterialCache& SolidMeshMaterialCache) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FDataflowDebugRenderSceneProxy::GetDynamicMeshElementsForView);

	const FConvexVolume AdjustedFrustum = AdjustViewFrustumForFarClipping(View, FarClippingDistance);

	FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);

	// Draw Lines
	constexpr bool bDepthBiasedLines = false, bThickLines = false;
	PDI->AddReserveLines(SDPG_World, DebugDrawData->Lines.Num(), bDepthBiasedLines, bThickLines);
	for (const FDebugLine& Line : DebugDrawData->Lines)
	{
		if (SegmentInFrustum(Line.Start, Line.End, AdjustedFrustum))
		{
			Line.Draw(PDI);
		}
	}

	// Draw Boxes
	for (const FDebugBox& Box : DebugDrawData->Boxes)
	{
		if (BoxInFrustum(Box.Box.TransformBy(Box.Transform), AdjustedFrustum))
		{
			Box.Draw(PDI, (Box.DrawTypeOverride != EDrawType::Invalid) ? Box.DrawTypeOverride : DrawType, DrawAlpha, DefaultMaterialCache, ViewIndex, Collector);
		}
	}

	// Draw Spheres
	for (const FSphere& Sphere : DebugDrawData->Spheres)
	{
		if (SphereInFrustum(Sphere.Location, Sphere.Radius, AdjustedFrustum))
		{
			Sphere.Draw(PDI, (Sphere.DrawTypeOverride != EDrawType::Invalid) ? Sphere.DrawTypeOverride : DrawType, DrawAlpha, DefaultMaterialCache, ViewIndex, Collector);
		}
	}

	// Draw Capsules
	constexpr double MinCapsuleHalfAxis = 1.0;
	for (const FCapsule& Capsule : DebugDrawData->Capsules)
	{
		// A bounding sphere is a cheap enough test
		const double TotalHalfLength = FMath::Max<double>(Capsule.HalfHeight - Capsule.Radius, MinCapsuleHalfAxis) + Capsule.Radius;
		const FVector SphereCenter = Capsule.Base + TotalHalfLength * Capsule.Z;

		if (SphereInFrustum(SphereCenter, TotalHalfLength, AdjustedFrustum))
		{
			Capsule.Draw(PDI, (Capsule.DrawTypeOverride != EDrawType::Invalid) ? Capsule.DrawTypeOverride : DrawType, DrawAlpha, DefaultMaterialCache, ViewIndex, Collector);
		}
	}

	// Draw Meshes
	constexpr bool bDisableMeshBackfaceCulling = false;
	constexpr bool bMeshReceivesDecals = false;
	for (const FMesh& Mesh : DebugDrawData->Meshes)
	{
		if (Mesh.Box.IsValid && !BoxInFrustum(Mesh.Box, AdjustedFrustum))
		{
			continue;
		}
		FDynamicMeshBuilder MeshBuilder(View->GetFeatureLevel());
		MeshBuilder.AddVertices(Mesh.Vertices);
		MeshBuilder.AddTriangles(Mesh.Indices);

		// FMaterialCache is not exported, and without a SolidMeshMaterial it falls back to the debug mesh material anyway
		const FColoredMaterialRenderProxy& MeshMaterial = Collector.AllocateOneFrameResource<FColoredMaterialRenderProxy>(GEngine->DebugMeshMaterial->GetRenderProxy(), Mesh.Color);
		MeshBuilder.GetMesh(FMatrix::Identity, &MeshMaterial, SDPG_World, bDisableMeshBackfaceCulling, bMeshReceivesDecals, ViewIndex, Collector);
	}

	// Draw Points
	for (const FDataflowDebugDrawData::FDebugPoint& Point : DebugDrawData->Points)
	{
		PDI->DrawPoint(Point.Position, Point.Color, Point.Size, Point.Priority);
	}

	// Draw Objects
	for (const TRefCountPtr<IDataflowDebugDrawObject>& Object : DebugDrawData->Objects)
	{
		if(Object.IsValid() && Object->IsA(FDataflowDebugDrawBaseObject::StaticType()))
		{
			static_cast<FDataflowDebugDrawBaseObject*>(Object.GetReference())->DrawDataflowElements(PDI);
		}
	}
}
