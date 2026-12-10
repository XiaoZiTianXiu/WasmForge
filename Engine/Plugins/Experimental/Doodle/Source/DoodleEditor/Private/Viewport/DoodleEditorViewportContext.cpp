// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorViewportContext.h"
#include "CanvasTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/ModelComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Debug/DebugDrawService.h"
#include "EditorViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Geometry/DoodleGeoCoverage.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionHitProxy.h"
#include "HModel.h"
#include "HitProxies.h"
#include "ImageCore.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Model.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "SceneView.h"
#include "SEditorViewport.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Slate/SceneViewport.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "ViewportToolbar/UnrealEdViewportToolbarContext.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Gets the owner of the component and the component, or the component alone if it has no owner */
TPair<UObject*, UObject*> GetComponentObject(UPrimitiveComponent* InComponent)
{
	AActor* const Owner = InComponent ? InComponent->GetOwner() : nullptr;
	if (Owner)
	{
		return MakeTuple<UObject*, UObject*>(Owner, InComponent);
	}
	return MakeTuple<UObject*, UObject*>(InComponent, nullptr);
}

/** Gets the object the hit proxy shows and the part of it that is shown. The object is null for a hit proxy that shows none, for example a gizmo. */
TPair<UObject*, UObject*> GetHitProxyObject(HHitProxy* InHitProxy)
{
	if (const HActor* const ActorProxy = HitProxyCast<HActor>(InHitProxy))
	{
		return MakeTuple<UObject*, UObject*>(ActorProxy->Actor.Get(), const_cast<UPrimitiveComponent*>(ActorProxy->PrimComponent.Get()));
	}

	// Instances that share a component count as one object, as the foliage of one type does
	if (const HInstancedStaticMeshInstance* const InstanceProxy = HitProxyCast<HInstancedStaticMeshInstance>(InHitProxy))
	{
		return GetComponentObject(InstanceProxy->Component.Get());
	}

	// A geometry collection has a hit proxy for each bone while its bones can be selected, for example in the fracture mode
	if (const HGeometryCollection* const GeometryCollectionProxy = HitProxyCast<HGeometryCollection>(InHitProxy))
	{
		return GetComponentObject(GeometryCollectionProxy->Component.Get());
	}

	// The BSP surfaces of a level belong to its model rather than to an actor
	if (const HModel* const ModelProxy = HitProxyCast<HModel>(InHitProxy))
	{
		return MakeTuple<UObject*, UObject*>(ModelProxy->GetModel(), ModelProxy->GetModelComponent());
	}

	return MakeTuple<UObject*, UObject*>(nullptr, nullptr);
}

/** Draws the viewport's debug draw services over its pixels, as they appear on screen. Leaves the pixels unchanged on failure. */
bool DrawDebugCanvas(FEditorViewportClient& InViewportClient, FSceneViewport& InSceneViewport, TArray<FColor>& InOutPixels)
{
	UWorld* const World = InViewportClient.GetWorld();
	if (!World)
	{
		return false;
	}

	const FIntPoint Size = InSceneViewport.GetSizeXY();
	if (InOutPixels.Num() != Size.X * Size.Y)
	{
		return false;
	}

	UTextureRenderTarget2D* const RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	RenderTarget->TargetGamma = InSceneViewport.GetDisplayGamma();
	RenderTarget->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, /*bInForceLinearGamma*/true);

	FTextureRenderTargetResource* const Resource = RenderTarget->GameThread_GetRenderTargetResource();
	if (!Resource)
	{
		return false;
	}

	ENQUEUE_RENDER_COMMAND(DoodleUploadViewportPixels)(
		[Resource, Pixels=InOutPixels, Size](FRHICommandListImmediate& RHICmdList)
		{
			RHICmdList.UpdateTexture2D(Resource->GetRenderTargetTexture()
				, 0
				, FUpdateTextureRegion2D(0, 0, 0, 0, Size.X, Size.Y)
				, Size.X * sizeof(FColor)
				, reinterpret_cast<const uint8*>(Pixels.GetData()));
		});

	FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(&InSceneViewport, InViewportClient.GetScene(), InViewportClient.EngineShowFlags)
		.SetRealtimeUpdate(InViewportClient.IsRealtime()));

	FSceneView* const View = InViewportClient.CalcSceneView(&ViewFamily);

	float DPIScale = 1.f;
	if (const FCanvas* const DebugCanvas = InSceneViewport.GetDebugCanvas())
	{
		DPIScale = DebugCanvas->GetDPIScale();
	}

	FCanvas Canvas(Resource, /*HitProxyConsumer*/nullptr, World, World->GetFeatureLevel(), FCanvas::CDM_DeferDrawing, DPIScale);

	UDebugDrawService::Draw(InViewportClient.EngineShowFlags, &InSceneViewport, View, &Canvas);
	Canvas.Flush_GameThread(/*bForce*/true);

	TArray<FColor> Pixels;
	if (!Resource->ReadPixels(Pixels) || Pixels.Num() != InOutPixels.Num())
	{
		return false;
	}

	InOutPixels = MoveTemp(Pixels);
	return true;
}

} // Anonymous namespace
} // Private

FViewportContext::FViewportContext(UUnrealEdViewportToolbarContext* InToolbarContext)
	: ViewportToolbarContext(InToolbarContext)
	, ViewportWeak(InToolbarContext ? InToolbarContext->Viewport : nullptr)
{
}

UObject* FViewportContext::GetProviderScope() const
{
	if (const TSharedPtr<const SEditorViewport> Viewport = ViewportWeak.Pin())
	{
		if (const TSharedPtr<const FEditorViewportClient> ViewportClient = Viewport->GetViewportClient())
		{
			return ViewportClient->GetWorld();
		}
	}
	return nullptr;
}

UObject* FViewportContext::OnFindContextObject(UClass* InContextObjectClass) const
{
	if (!InContextObjectClass)
	{
		return nullptr;
	}

	if (ViewportToolbarContext && ViewportToolbarContext->IsA(InContextObjectClass))
	{
		return ViewportToolbarContext.Get();
	}

	UObject* const Scope = GetProviderScope();
	return Scope && Scope->IsA(InContextObjectClass) ? Scope : nullptr;
}

ESizeMode FViewportContext::GetSizeMode() const
{
	// TODO: Not yet covering the case when axis constraint is changed by bUseControllingActorViewInfo and ControllingActorAspectRatioAxisConstraint.
	// Also, other Viewports might have different axis constraint rules. But there's no generic way of knowing the axis constraint each SEditorViewport is using.
	const EAspectRatioAxisConstraint AxisConstraint = GetDefault<ULevelEditorViewportSettings>()->AspectRatioAxisConstraint;

	switch (AxisConstraint)
	{
	case AspectRatio_MaintainYFOV:
		return ESizeMode::FitHeight;

	case AspectRatio_MaintainXFOV:
		return ESizeMode::FitWidth;

	case AspectRatio_MajorAxisFOV:
		if (const TSharedPtr<const SEditorViewport> Viewport = ViewportWeak.Pin())
		{
			if (const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport->GetViewportClient())
			{
				FIntPoint ViewportOrigin = FIntPoint::ZeroValue;
				FIntPoint ViewportSize = FIntPoint::ZeroValue;

				ViewportClient->GetViewportDimensions(ViewportOrigin, ViewportSize);

				return ViewportSize.X > ViewportSize.Y
					? ESizeMode::FitWidth
					: ESizeMode::FitHeight;
			}
		}
		return ESizeMode::FitWidth;

	default:
		break;
	}

	ensureMsgf(0, TEXT("Unable to determine the Doodle Canvas size mode. Is there an unhandled AspectRatioAxisConstraint entry?"));
	return ESizeMode::Fit;
}

TOptional<FIntPoint> FViewportContext::GetCaptureSize() const
{
	if (const TSharedPtr<FSceneViewport> SceneViewport = GetSceneViewport())
	{
		return SceneViewport->GetSizeXY();
	}
	return FIntPoint::ZeroValue;
}

bool FViewportContext::CaptureImage(TFunctionRef<void(FImageView)> InFunc) const
{
	const TSharedPtr<FSceneViewport> SceneViewport = GetSceneViewport();
	if (!SceneViewport)
	{
		return false;
	}

	TArray<FColor> Pixels;
	const FIntPoint Size = SceneViewport->GetSizeXY();
	if (!SceneViewport->ReadPixels(Pixels) || Pixels.Num() != Size.X * Size.Y)
	{
		return false;
	}

	// Viewport alpha is not opacity
	for (FColor& Pixel : Pixels)
	{
		Pixel.A = 255;
	}

	if (const TSharedPtr<SEditorViewport> Viewport = ViewportWeak.Pin())
	{
		if (const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport->GetViewportClient())
		{
			Private::DrawDebugCanvas(*ViewportClient, *SceneViewport, Pixels);
		}
	}

	InFunc(FImageView(Pixels.GetData(), Size.X, Size.Y, EGammaSpace::sRGB));
	return true;
}

bool FViewportContext::VisitCoveredObjects(TConstArrayView<FPixelMask> InMasks, TFunctionRef<void(int32, const FEditorContextCoveredObject&)> InFunc) const
{
	const TSharedPtr<FSceneViewport> SceneViewport = GetSceneViewport();
	if (!SceneViewport.IsValid())
	{
		return false;
	}

	// Stereo viewports have no hit proxies to read
	if (GEngine && GEngine->IsStereoscopic3D(SceneViewport.Get()))
	{
		return false;
	}

	const FIntRect ViewportRect(FIntPoint::ZeroValue, SceneViewport->GetSizeXY());
	if (InMasks.IsEmpty() || ViewportRect.Area() <= 0)
	{
		return true;
	}

	const TArray<FColor>& HitProxyColors = SceneViewport->GetRawHitProxyData(ViewportRect);
	if (!ensure(HitProxyColors.Num() == ViewportRect.Area()))
	{
		return false;
	}

	// One object can have several hit proxies, for example one for each section of a mesh
	TArray<FEditorContextCoveredObject> Objects;
	TMap<TPair<UObject*, UObject*>, int32> ObjectIndices;
	TMap<FColor, int32> ObjectIndicesByColor;
	auto FindObjectIndex = [&Objects, &ObjectIndices, &ObjectIndicesByColor](FColor InColor)->int32
		{
			if (const int32* const FoundIndex = ObjectIndicesByColor.Find(InColor))
			{
				return *FoundIndex;
			}

			int32 ObjectIndex = INDEX_NONE;
			const TPair<UObject*, UObject*> Object = Private::GetHitProxyObject(GetHitProxyById(FHitProxyId(InColor)));
			if (Object.Key)
			{
				ObjectIndex = ObjectIndices.FindOrAdd(Object, Objects.Num());
				if (ObjectIndex == Objects.Num())
				{
					Objects.Add(FEditorContextCoveredObject
						{
							.Object = Object.Key,
							.Subobject = Object.Value,
						});
				}
			}
			ObjectIndicesByColor.Add(InColor, ObjectIndex);
			return ObjectIndex;
		};

	// Neighbor pixels mostly show the same hit proxy, so the object of the last one is kept
	FColor LastColor = HitProxyColors[0];
	int32 LastObjectIndex = FindObjectIndex(LastColor);
	for (const FColor& Color : HitProxyColors)
	{
		if (Color != LastColor)
		{
			LastColor = Color;
			LastObjectIndex = FindObjectIndex(Color);
		}

		if (LastObjectIndex != INDEX_NONE)
		{
			++Objects[LastObjectIndex].TotalPixelCount;
		}
	}

	TArray<int32> PixelCounts;
	for (int32 MaskIndex = 0; MaskIndex < InMasks.Num(); ++MaskIndex)
	{
		const FPixelMask& Mask = InMasks[MaskIndex];
		FIntRect Rect = Mask.Rect;
		Rect.Clip(ViewportRect);

		PixelCounts.Init(0, Objects.Num());
		for (int32 Y = Rect.Min.Y; Y < Rect.Max.Y; ++Y)
		{
			for (int32 X = Rect.Min.X; X < Rect.Max.X; ++X)
			{
				if (!Mask.IsCovered(FIntPoint(X, Y)))
				{
					continue;
				}

				const FColor Color = HitProxyColors[Y * ViewportRect.Width() + X];
				if (Color != LastColor)
				{
					LastColor = Color;
					LastObjectIndex = FindObjectIndex(Color);
				}

				if (LastObjectIndex != INDEX_NONE)
				{
					++PixelCounts[LastObjectIndex];
				}
			}
		}

		for (int32 ObjectIndex = 0; ObjectIndex < Objects.Num(); ++ObjectIndex)
		{
			if (PixelCounts[ObjectIndex] > 0)
			{
				FEditorContextCoveredObject CoveredObject = Objects[ObjectIndex];
				CoveredObject.PixelCount = PixelCounts[ObjectIndex];
				InFunc(MaskIndex, CoveredObject);
			}
		}
	}
	return true;
}

TSharedPtr<FSceneViewport> FViewportContext::GetSceneViewport() const
{
	if (const TSharedPtr<SEditorViewport> Viewport = ViewportWeak.Pin())
	{
		return Viewport->GetSceneViewport();
	}
	return nullptr;
}

FString FViewportContext::GetDescription() const
{
	if (const TSharedPtr<const SEditorViewport> Viewport = ViewportWeak.Pin())
	{
		return Viewport->GetTypeAsString();
	}
	return FString();
}

} // UE::Doodle
