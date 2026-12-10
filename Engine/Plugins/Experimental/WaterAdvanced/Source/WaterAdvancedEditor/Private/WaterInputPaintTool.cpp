// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterInputPaintTool.h"

#include "WaterAdvancedEditorModule.h" // LogWaterAdvancedEditor
#include "ShallowWaterRiverActor.h"
#include "InteractiveToolManager.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "CollisionQueryParams.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"

namespace
{
	UShallowWaterRiverComponent* FindSelectedRiverComponent(const FToolBuilderState& SceneState)
	{
		for (AActor* Actor : SceneState.SelectedActors)
		{
			if (Actor)
			{
				if (UShallowWaterRiverComponent* Comp = Actor->FindComponentByClass<UShallowWaterRiverComponent>())
				{
					return Comp;
				}
			}
		}
		return nullptr;
	}
}

// --- Builder ---

bool UWaterInputPaintToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return FindSelectedRiverComponent(SceneState) != nullptr;
}

UInteractiveTool* UWaterInputPaintToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UWaterInputPaintTool* Tool = NewObject<UWaterInputPaintTool>(SceneState.ToolManager);
	Tool->SetTargetComponent(FindSelectedRiverComponent(SceneState));
	Tool->SetWorld(SceneState.World); // UMeshSurfacePointTool TargetWorld (HitTest uses the component's world directly)
	return Tool;
}

// --- Properties (button forwarders) ---

void UWaterInputPaintToolProperties::ClearActiveChannel()
{
	if (OwningTool.IsValid())
	{
		OwningTool->ClearActiveChannel();
	}
}

// --- Tool ---

void UWaterInputPaintTool::Setup()
{
	// UBaseBrushTool::Setup creates BrushProperties, the brush-stamp indicator gizmo, the brush-adjust
	// behaviors, and (via UMeshSurfacePointTool) the click-drag + hover behaviors with Shift/Ctrl modifiers.
	UBaseBrushTool::Setup();

	// Paint in world units: the brush radius is a world-cm value projected per-axis into canvas UV, so use the
	// explicit-radius mode rather than dimension-relative sizing. Falloff isn't wired into the stamp yet, so
	// hide that slider to avoid a dead control.
	if (BrushProperties)
	{
		BrushProperties->bSpecifyRadius = true;
		BrushProperties->BrushRadius = 200.0f;
		BrushProperties->BrushStrength = 1.0f;
		BrushProperties->bShowFalloff = false;
		RecalculateBrushRadius();
	}

	Properties = NewObject<UWaterInputPaintToolProperties>(this);
	Properties->OwningTool = this;
	AddToolPropertySource(Properties);

	if (UShallowWaterRiverComponent* Comp = TargetComponent.Get())
	{
		// Make sure the river has a surface to trace against before painting starts. Editor
		// reregisters (e.g. a Render State edit) and PIE round-trips tear down the heightfield
		// collision the brush relies on without rebuilding it, which otherwise leaves the tool
		// active but unable to hit the water (every click falls through to camera navigation).
		Comp->EnsureInputPaintCollision();

		if (!Comp->EnsureInputPaintCanvases())
		{
			UE_LOG(LogWaterAdvancedEditor, Warning, TEXT("Failed to allocate paint canvases for %s (no valid water bodies?)"), *Comp->GetName());
		}

		// Swap the water bodies to the live preview material for the starting channel.
		LastPreviewChannel = Properties->Channel;
		Comp->BeginInputPaintPreview(LastPreviewChannel);
	}
	else
	{
		UE_LOG(LogWaterAdvancedEditor, Warning, TEXT("Tool Setup with no target component (is a ShallowWaterRiver selected?)"));
	}
}

void UWaterInputPaintTool::OnTick(float DeltaTime)
{
	UBaseBrushTool::OnTick(DeltaTime);

	// Push channel changes from the property panel to the live preview (cheap; no-op if unchanged).
	if (Properties && Properties->Channel != LastPreviewChannel)
	{
		LastPreviewChannel = Properties->Channel;
		if (UShallowWaterRiverComponent* Comp = TargetComponent.Get())
		{
			Comp->SetInputPaintPreviewChannel(LastPreviewChannel);
		}
	}
}

void UWaterInputPaintTool::Shutdown(EToolShutdownType ShutdownType)
{
	// Restore the water bodies' original materials, then persist whatever was painted this session.
	if (UShallowWaterRiverComponent* Comp = TargetComponent.Get())
	{
		Comp->EndInputPaintPreview();
		Comp->BakeInputPaintTextures();
	}

	// Base teardown destroys the brush-stamp indicator gizmo.
	UBaseBrushTool::Shutdown(ShutdownType);
}

double UWaterInputPaintTool::EstimateMaximumTargetDimension()
{
	if (UShallowWaterRiverComponent* Comp = TargetComponent.Get())
	{
		FVector Origin;
		FVector2D WorldSize;
		FIntPoint Res;
		if (Comp->ComputeSimTransform(Origin, WorldSize, Res))
		{
			return FMath::Max(WorldSize.X, WorldSize.Y);
		}
	}
	return 10000.0;
}

bool UWaterInputPaintTool::TraceToWater(const FRay& Ray, FVector& OutWorldPoint) const
{
	UShallowWaterRiverComponent* Comp = TargetComponent.Get();
	if (!Comp)
	{
		return false;
	}

	UWorld* World = Comp->GetWorld();
	if (!World)
	{
		return false;
	}

	const FVector Start = Ray.Origin;
	const FVector Dir = Ray.Direction;
	const double TraceDist = 1.0e8; // ~1000 km: comfortably spans any river from any editor camera distance
	const FVector End = Start + Dir * TraceDist;

	// Trace by the water OBJECT channel rather than a trace channel. Both representations of the river
	// surface carry the water body's object type (FCC_Object_Water): the spline-mesh convexes restore it in
	// CopySharedCollisionSettingsToComponent, and the baked heightfield actor is built with it in
	// CreateHeightfieldPhysicsActor. So a single object-query hits whichever collision currently exists
	// (spline convex pre-bake, heightfield post-bake) across the bake<->preview<->render cycles, and -
	// because the landscape is WorldStatic, not the water object type - never punches through to it. The
	// water bodies' profile responds Overlap (not Block) to trace channels, which is exactly why a
	// LineTraceByChannel would fall through to the landscape and yield the camera-dependent XY offset.
	//
	// Channel selection: an explicit InputPaintTraceChannel override (anything other than the default
	// ECC_WorldStatic) is used directly, for projects that route water collision through a custom channel.
	// Otherwise we auto-detect from the water body's own object channel (FCC_Object_Water in Fortnite).
	ECollisionChannel WaterObjectType = Comp->InputPaintTraceChannel;
	if (WaterObjectType == ECC_WorldStatic)
	{
		for (const TSoftObjectPtr<AWaterBody>& CurrWaterBody : Comp->SourceRiverWaterBodies)
		{
			if (AWaterBody* WaterBodyActor = CurrWaterBody.Get())
			{
				if (UWaterBodyComponent* CurrWaterBodyComponent = WaterBodyActor->GetWaterBodyComponent())
				{
					WaterObjectType = CurrWaterBodyComponent->GetCollisionObjectType();
					break;
				}
			}
		}
	}

	FCollisionObjectQueryParams ObjectParams(WaterObjectType);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(WaterInputPaintTrace), /*bTraceComplex=*/true);
	FHitResult Hit;
	// IsPaintableWaterBody restricts the hit to THIS river's water bodies (not some other lake/ocean
	// sharing the water object channel) and acts as the water-only paint stencil.
	if (World->LineTraceSingleByObjectType(Hit, Start, End, ObjectParams, Params)
		&& Comp->IsPaintableWaterBody(Hit.GetActor()))
	{
		OutWorldPoint = Hit.ImpactPoint;
		return true;
	}
	return false;
}

bool UWaterInputPaintTool::ComputeCanvasUV(const FVector& WorldPoint, FVector2D& OutUV) const
{
	UShallowWaterRiverComponent* Comp = TargetComponent.Get();
	if (!Comp)
	{
		return false;
	}

	FVector Origin;
	FVector2D WorldSize;
	FIntPoint Res;
	if (!Comp->ComputeSimTransform(Origin, WorldSize, Res))
	{
		return false;
	}

	// Origin (SystemPos) is the CENTER of the region and WorldSize is the FULL size (the Niagara grid spans
	// center +/- WorldSize/2), so the +0.5 maps the centered region to [0,1] UV. Matches the material's
	// BakedWaterSimLocation/BakedWaterSimSize sampling convention.
	const FVector2D UV(
		(WorldPoint.X - Origin.X) / WorldSize.X + 0.5,
		(WorldPoint.Y - Origin.Y) / WorldSize.Y + 0.5);

	// Only paint within the sim region footprint.
	if (UV.X < 0.0 || UV.X > 1.0 || UV.Y < 0.0 || UV.Y > 1.0)
	{
		return false;
	}

	OutUV = UV;
	return true;
}

bool UWaterInputPaintTool::HitTest(const FRay& Ray, FHitResult& OutHit)
{
	FVector WorldPoint;
	if (!TraceToWater(Ray, WorldPoint))
	{
		return false;
	}

	FVector2D UV;
	if (!ComputeCanvasUV(WorldPoint, UV))
	{
		return false; // hit water but outside the paintable sim region
	}

	// Populate enough of the hit for the brush indicator (position + an up normal for the ring orientation).
	OutHit.bBlockingHit = true;
	OutHit.Location = WorldPoint;
	OutHit.ImpactPoint = WorldPoint;
	OutHit.Normal = FVector::UpVector;
	OutHit.ImpactNormal = FVector::UpVector;
	OutHit.Distance = static_cast<float>((WorldPoint - Ray.Origin).Size());
	return true;
}

void UWaterInputPaintTool::StampAlongRay(const FRay& Ray)
{
	UShallowWaterRiverComponent* Comp = TargetComponent.Get();
	if (!Comp || !Properties)
	{
		return;
	}

	FVector WorldPoint;
	if (!TraceToWater(Ray, WorldPoint))
	{
		return;
	}

	FVector2D UV;
	if (!ComputeCanvasUV(WorldPoint, UV))
	{
		return;
	}

	FVector Origin;
	FVector2D WorldSize;
	FIntPoint Res;
	if (!Comp->ComputeSimTransform(Origin, WorldSize, Res))
	{
		return;
	}

	// World-cm brush radius -> per-axis UV radius keeps the stamp circular in world space on non-square grids.
	const double Radius = GetCurrentBrushRadius();
	const FVector2D RadiusUV(Radius / WorldSize.X, Radius / WorldSize.Y);
	// Shift = erase (inherited GetShiftToggle, latched at stroke start by the base click-drag behavior).
	Comp->StampInputPaint(Properties->Channel, UV, RadiusUV, BrushProperties->BrushStrength, GetShiftToggle());
}

void UWaterInputPaintTool::OnBeginDrag(const FRay& Ray)
{
	UBaseBrushTool::OnBeginDrag(Ray); // updates LastBrushStamp / indicator
	StampAlongRay(Ray);
}

void UWaterInputPaintTool::OnUpdateDrag(const FRay& Ray)
{
	UBaseBrushTool::OnUpdateDrag(Ray); // updates LastBrushStamp / indicator
	StampAlongRay(Ray);
}

void UWaterInputPaintTool::ClearActiveChannel()
{
	if (UShallowWaterRiverComponent* Comp = TargetComponent.Get())
	{
		Comp->ClearInputPaintCanvas(Properties ? Properties->Channel : EWaterInputPaintChannel::Acceleration);
	}
}
