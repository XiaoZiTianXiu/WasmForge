// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataflowContent.h"
#include "Debug/DebugDrawComponent.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"
#include "DataflowDebugDrawComponent.generated.h"

struct IDataflowDebugDrawObject;

/**
 * Primitives drawn by the dataflow debug draw component.
 * Once handed to the component, the data is shared with the render thread and must not be modified anymore.
 */
struct FDataflowDebugDrawData
{
	struct FDebugPoint
	{
		FVector Position;
		float	Size = 0;
		FLinearColor Color = FLinearColor::White;
		ESceneDepthPriorityGroup Priority = ESceneDepthPriorityGroup::SDPG_World;
	};

	TArray<FDebugRenderSceneProxy::FDebugLine> Lines;
	TArray<FDebugRenderSceneProxy::FDebugBox> Boxes;
	TArray<FDebugRenderSceneProxy::FSphere> Spheres;
	TArray<FDebugRenderSceneProxy::FCapsule> Capsules;
	TArray<FDebugRenderSceneProxy::FMesh> Meshes;
	TArray<FDebugRenderSceneProxy::FText3d> Texts;
	TArray<FDebugPoint> Points;

	/** List of user provided dataflow objects to draw */
	TArray<TRefCountPtr<IDataflowDebugDrawObject>> Objects;

	/** World space bounds of all the primitives, computed when the data is handed to the component */
	FBox Bounds = FBox(ForceInit);

	DATAFLOWENGINE_API void ComputeBounds();
};

using FDataflowDebugDrawDataRef = TSharedRef<const FDataflowDebugDrawData, ESPMode::ThreadSafe>;

UCLASS(MinimalAPI)
class UDataflowDebugDrawComponent : public UDebugDrawComponent
{
	GENERATED_BODY()

public:
	/** Replace the primitives to draw and recreate the render state */
	DATAFLOWENGINE_API void SetDebugDrawData(FDataflowDebugDrawDataRef InDebugDrawData);

private:
	virtual FDebugRenderSceneProxy* CreateDebugSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

	/** Shared with the scene proxy so that recreating the proxy does not duplicate the primitives */
	TSharedPtr<const FDataflowDebugDrawData> DebugDrawData;
};

class FDataflowDebugRenderSceneProxy final : public FDebugRenderSceneProxy
{
public:

	FDataflowDebugRenderSceneProxy(const UPrimitiveComponent* InComponent, FDataflowDebugDrawDataRef InDebugDrawData);

private:

	/** Owned jointly with the component; immutable so the render thread can read it without synchronization */
	FDataflowDebugDrawDataRef DebugDrawData;

	virtual void GetDynamicMeshElementsForView(const FSceneView* View, const int32 ViewIndex, const FSceneViewFamily& ViewFamily, const uint32 VisibilityMap, FMeshElementCollector& Collector, FMaterialCache& DefaultMaterialCache, FMaterialCache& SolidMeshMaterialCache) const override;
	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override;
};
