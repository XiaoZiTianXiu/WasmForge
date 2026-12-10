// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDoodleSlateCanvasImpl.h"
#include "Algo/IndexOf.h"
#include "Brushes/SlateBorderBrush.h"
#include "DoodleScene.h"
#include "DoodleSceneFunctions.h"
#include "DoodleSlateCanvasDrawer.h"
#include "DoodleSlateEraseMask.h"
#include "DoodleSlatePreviewCanvasDrawer.h"
#include "DoodleView.h"
#include "DoodleViewFunctions.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/ICursor.h"
#include "Misc/EnumerateRange.h"
#include "Misc/Zip.h"
#include "Primitives/DoodleEraser.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RenderingThread.h"
#include "Styling/StyleColors.h"

#define LOCTEXT_NAMESPACE "SDoodleSlateCanvas"

namespace UE::Doodle
{
namespace Private
{
namespace
{

FBox2f GeometryBoxToLocal(const FSlateSceneDrawParams& InDrawParams, const FBox2f& InBox)
{
	if (InBox.bIsValid)
	{
		return FBox2f(InBox.Min * InDrawParams.GeometryScale + InDrawParams.GeometryOffset, InBox.Max * InDrawParams.GeometryScale + InDrawParams.GeometryOffset);
	}
	return FBox2f(ForceInit);
}

FBox2f LocalBoxToGeometry(const FSlateSceneDrawParams& InDrawParams, const FBox2f& InBox)
{
	if (InBox.bIsValid && !FMath::IsNearlyZero(InDrawParams.GeometryScale))
	{
		const float InvScale = 1.f / InDrawParams.GeometryScale;
		return FBox2f((InBox.Min - InDrawParams.GeometryOffset) * InvScale, (InBox.Max - InDrawParams.GeometryOffset) * InvScale);
	}
	return FBox2f(ForceInit);
}

/** Updates the bounding box of the selection from the placed primitives */
void UpdateSelectionBoundingBox(FSlateSceneInstance& Instance)
{
	const TConstArrayView<FBox2f> BoundingBoxes = Instance.GeometryPlacement.PrimitiveBoundingBoxes;

	Instance.SelectionBoundingBox = FBox2f(ForceInit);
	for (int32 PrimitiveIndex : Instance.SelectedPrimitives)
	{
		if (ensure(BoundingBoxes.IsValidIndex(PrimitiveIndex)))
		{
			Instance.SelectionBoundingBox += BoundingBoxes[PrimitiveIndex];
		}
	}
}

/** Updates the selected primitives for the canvas drawer */
void UpdateSelectedPrimitives(FSlateSceneInstance& Instance, const TSet<FGuid>& InSelectedIds)
{
	if (!Instance.CanvasDrawer.IsValid())
	{
		return;
	}

	Instance.SelectedPrimitives.Reset();
	Instance.SelectedPrimitives.Reserve(FMath::Min(InSelectedIds.Num(), Instance.GeometryPrimitives.Ids.Num()));

	for (TConstEnumerateRef<FGuid> PrimitiveId : EnumerateRange(Instance.GeometryPrimitives.Ids))
	{
		if (InSelectedIds.Contains(*PrimitiveId))
		{
			Instance.SelectedPrimitives.Add(PrimitiveId.GetIndex());
		}
	}

	UpdateSelectionBoundingBox(Instance);

	ENQUEUE_RENDER_COMMAND(DoodleSlateSceneSelectionUpdate)(
		[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak(), SelectedPrimitives=Instance.SelectedPrimitives](FRHICommandListImmediate& RHICmdList) mutable
		{
			if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
			{
				Drawer->SetSelectedPrimitives_RenderThread(MoveTemp(SelectedPrimitives));
			}
		});
}

/** Builds the erase data of the scene from its view scene's erasers and the geometry already built, handing it to the drawer */
void BuildSceneErase(FSlateSceneInstance& Instance, const FDoodleScene& InSourceScene)
{
	Instance.EraseChangeId = InSourceScene.GetEraseChangeId();

	const TSharedRef<FGeometrySceneErase> GeometryErase = MakeShared<FGeometrySceneErase>();
	BuildGeometrySceneErase(*GeometryErase, Instance.GeometryCache, Instance.GeometryPrimitives, Instance.ViewScene);

	Instance.GeometryErase = GeometryErase;

	ENQUEUE_RENDER_COMMAND(DoodleSlateSceneEraseUpdate)(
		[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak(), GeometryErase=Instance.GeometryErase](FRHICommandListImmediate& RHICmdList) mutable
		{
			if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
			{
				Drawer->SetGeometryErase_RenderThread(MoveTemp(GeometryErase));
			}
		});
}

/** Rebuilds the erase data of the scene through the given transform */
void RebuildSceneErase(FSlateSceneInstance& Instance, const FDoodleScene& InSourceScene, const FViewTransform& InGeometryTransform)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::RebuildSceneErase);

	ViewTransformErasers(Instance.ViewScene.Erasers, InSourceScene.Erasers, InGeometryTransform);
	BuildSceneErase(Instance, InSourceScene);
}

/**
 * Builds the geometry of the scene through the given transform and places it, handing both to the drawer.
 * The primitives are only gathered again when the geometry of the scene changed, rather than only the transform.
 */
void RebuildSceneGeometry(FSlateSceneInstance& Instance, const FDoodleScene& InSourceScene, const FViewTransform& InGeometryTransform, const FGeometryOptions& InOptions, bool bInGeometryChanged)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::RebuildSceneGeometry);

	if (bInGeometryChanged)
	{
		Instance.GeometryChangeId = InSourceScene.GetGeometryChangeId();
		Instance.ViewScene = InSourceScene;
		GatherGeometryScenePrimitives(Instance.GeometryPrimitives, InSourceScene);
	}

	Instance.TransformChangeId = InSourceScene.GetTransformChangeId();

	// Transform points and vectors from scene into TransformedScene
	ViewTransformScene(Instance.ViewScene, InSourceScene, InGeometryTransform);

	// Built into a scene of its own rather than over the last one, which the drawer may still be reading
	const TSharedRef<FGeometryScene> GeometryScene = MakeShared<FGeometryScene>();
	BuildGeometryScene(*GeometryScene, Instance.GeometryCache, Instance.GeometryPrimitives, Instance.ViewScene, InOptions);

	Instance.GeometryScene = GeometryScene;

	PlaceGeometryScenePrimitives(Instance.GeometryPlacement, *GeometryScene, Instance.GeometryPrimitives, Instance.ViewScene);

	ENQUEUE_RENDER_COMMAND(DoodleSlateSceneGeometryUpdate)(
		[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak(), GeometryScene=Instance.GeometryScene, PrimitiveTransforms=Instance.GeometryPlacement.PrimitiveTransforms](FRHICommandListImmediate& RHICmdList) mutable
		{
			if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
			{
				Drawer->SetGeometryScene_RenderThread(MoveTemp(GeometryScene), MoveTemp(PrimitiveTransforms));
			}
		});

	// The erase data indexes into the primitives and keeps only what is near their geometry, so it has to follow it
	BuildSceneErase(Instance, InSourceScene);
}

/** Places the geometry already built through the scene transforms of the scene */
void PlaceSceneGeometry(FSlateSceneInstance& Instance, const FDoodleScene& InSourceScene, const FViewTransform& InGeometryTransform)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::PlaceSceneGeometry);

	Instance.TransformChangeId = InSourceScene.GetTransformChangeId();

	ViewTransformSceneTransforms(Instance.ViewScene, InSourceScene, InGeometryTransform);
	PlaceGeometryScenePrimitives(Instance.GeometryPlacement, *Instance.GeometryScene, Instance.GeometryPrimitives, Instance.ViewScene);

	ENQUEUE_RENDER_COMMAND(DoodleSlateScenePlacementUpdate)(
		[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak(), PrimitiveTransforms=Instance.GeometryPlacement.PrimitiveTransforms](FRHICommandListImmediate& RHICmdList) mutable
		{
			if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
			{
				Drawer->SetPrimitiveTransforms_RenderThread(MoveTemp(PrimitiveTransforms));
			}
		});
}

/** The change that painting a scene instance made to its geometry */
enum class EGeometryUpdate : uint8
{
	/** The geometry stayed as it was */
	None,

	/** The primitives were placed anew in the same geometry scene */
	Placed,

	/** The geometry scene was rebuilt */
	Rebuilt,
};

/** Updates the elements of the scene instance that changed and paints it. Returns how its geometry was updated. */
EGeometryUpdate PaintSceneInstance(FSlateWindowElementList& OutDrawElements
	, FSlateSceneInstance& Instance
	, const FDoodleScene& InSourceScene
	, const FViewBox& InViewBox
	, FSlateSceneDrawParams InDrawParams
	, const FGeometryOptions& InOptions
	, int32 InLayerId)
{
	if (!Instance.CanvasDrawer.IsValid())
	{
		return EGeometryUpdate::None;
	}

	const FViewTransform ViewTransform(
		{
			.ViewBox = InViewBox,
			.Viewport = InDrawParams.Viewport,
			.SizeMode = InDrawParams.SizeMode
		});

	const FViewTransform GeometryTransform = MakeGeometryTransform(ViewTransform);
	InDrawParams.GeometryScale = ViewTransform.GetScalarScale();
	InDrawParams.GeometryOffset = ViewTransform.TransformPoint(ViewTransform.GetViewBox().Position);

	const bool bGeometryChanged = !Instance.GeometryChangeId.IsSet() || InSourceScene.GetGeometryChangeId() != *Instance.GeometryChangeId;
	const bool bEraseChanged = !Instance.EraseChangeId.IsSet() || InSourceScene.GetEraseChangeId() != *Instance.EraseChangeId;
	const bool bTransformChanged = !Instance.TransformChangeId.IsSet() || InSourceScene.GetTransformChangeId() != *Instance.TransformChangeId;
	const bool bGeometryTransformChanged = !Instance.GeometryTransform.IsSet() || !Instance.GeometryTransform->Equals(GeometryTransform);
	const bool bDrawParamsChanged = !Instance.DrawParams.Equals(InDrawParams);

	// A scene whose geometry is unchanged only needs placing anew when its scene transforms changed
	const bool bGeometryRebuilt = bGeometryChanged || bGeometryTransformChanged;
	const bool bGeometryPlaced = !bGeometryRebuilt && bTransformChanged;

	Instance.DrawParams = InDrawParams;
	Instance.GeometryTransform = GeometryTransform;

	if (bGeometryRebuilt)
	{
		// The erasers move with the transform. A primitive whose geometry doesn't move keeps its cache entry, so its erase data is built again.
		if (bGeometryTransformChanged)
		{
			ResetGeometryCacheErase(Instance.GeometryCache);
		}
		RebuildSceneGeometry(Instance, InSourceScene, GeometryTransform, InOptions, bGeometryChanged);
	}
	else
	{
		// Erasing leaves the geometry as built, so only the erase data needs building again
		if (bEraseChanged)
		{
			RebuildSceneErase(Instance, InSourceScene, GeometryTransform);
		}

		if (bGeometryPlaced)
		{
			PlaceSceneGeometry(Instance, InSourceScene, GeometryTransform);
		}
	}

	if (bGeometryRebuilt || bDrawParamsChanged)
	{
		ENQUEUE_RENDER_COMMAND(DoodleSlateSceneDrawParamsUpdate)(
			[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak(), DrawParams=Instance.DrawParams](FRHICommandListImmediate& RHICmdList) mutable
			{
				if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
				{
					Drawer->SetDrawParams_RenderThread(MoveTemp(DrawParams));
				}
			});
	}

	FSlateDrawElement::MakeCustom(OutDrawElements, InLayerId, Instance.CanvasDrawer);

	if (bGeometryRebuilt)
	{
		return EGeometryUpdate::Rebuilt;
	}

	if (bGeometryPlaced)
	{
		return EGeometryUpdate::Placed;
	}

	return EGeometryUpdate::None;
}

/** Paints the selection box, given in the canvas' local space */
void PaintSelectionBox(const FBox2f& InLocalBox, const FSlateSceneDrawParams& InDrawParams, const FGeometry& InAllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 InLayerId)
{
	// Ensure that the box also considers the outline thickness of the selections so that these don't leak out.
	const FBox2f Box = InLocalBox.ExpandBy(static_cast<float>(InDrawParams.SelectionOutlineThickness + 1));

	const FSlateBorderBrush SelectionBrush(NAME_None, FMargin(2.f));

	FSlateDrawElement::MakeBox(OutDrawElements
		, InLayerId
		, InAllottedGeometry.ToPaintGeometry(Box.GetSize(), FSlateLayoutTransform(1.f, Box.Min))
		, &SelectionBrush
		, ESlateDrawEffect::None
		, InDrawParams.SelectionOutlineColor);
}

void ReleaseSceneCache(const FSlateSceneInstance& Instance)
{
	if (!Instance.CanvasDrawer.IsValid())
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(DoodleSlateSceneCacheRelease)(
		[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak()](FRHICommandListImmediate& RHICmdList)
		{
			if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
			{
				Drawer->ReleaseSceneCache_RenderThread();
			}
		});
}

/** Hands a dropped drawer to the render thread, which releases it once it is done with any command still referencing it */
void ReleaseCanvasDrawer(TSharedPtr<FSlateCanvasDrawerBase>&& InCanvasDrawer)
{
	if (!InCanvasDrawer.IsValid())
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(DoodleSlateCanvasDrawerRelease)(
		[CanvasDrawer=MoveTemp(InCanvasDrawer)](FRHICommandListImmediate& RHICmdList) mutable
		{
			CanvasDrawer.Reset();
		});
}

void ReleaseEraseMask(TSharedPtr<FSlateEraseMask>&& InEraseMask)
{
	if (!InEraseMask.IsValid())
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(DoodleSlateEraseMaskRelease)(
		[EraseMask=MoveTemp(InEraseMask)](FRHICommandListImmediate& RHICmdList) mutable
		{
			EraseMask.Reset();
		});
}

void SetSceneEraseMask(const FSlateSceneInstance& Instance, TSharedPtr<FSlateEraseMask> InEraseMask)
{
	if (!Instance.CanvasDrawer.IsValid())
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(DoodleSlateSceneEraseMaskUpdate)(
		[CanvasDrawerWeak=Instance.CanvasDrawer->AsWeak(), EraseMask=MoveTemp(InEraseMask)](FRHICommandListImmediate& RHICmdList) mutable
		{
			if (TSharedPtr<FSlateCanvasDrawerBase> Drawer = CanvasDrawerWeak.Pin())
			{
				Drawer->SetEraseMask_RenderThread(MoveTemp(EraseMask));
			}
		});
}

/** Returns true while the engine runs at a low frame rate to save CPU, e.g. when the editor is in the background */
bool ShouldThrottle()
{
	return GEngine && GEngine->ShouldThrottleCPUUsage();
}

} // Anonymous namespace
} // Private

TSharedRef<SSlateCanvas> SSlateCanvas::New()
{
	return MakeShared<SSlateCanvasImpl>();
}

FViewBox SSlateCanvas::GetDefaultViewBox()
{
	return FViewBox
		{
			.Position = FVector2f::ZeroVector,
			.Size = FVector2f(1920.f, 1080.f)
		};
}

SSlateCanvasImpl::SSlateCanvasImpl()
	: CurrentTool(FSlateDefaultTool())
	, StylusProcessor(this)
{
}

SSlateCanvasImpl::~SSlateCanvasImpl()
{
	if (StylusRegistrationHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnPreTick().Remove(StylusRegistrationHandle);
	}

	if (bOSCursorHidden && FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<ICursor> PlatformCursor = FSlateApplication::Get().GetPlatformCursor())
		{
			PlatformCursor->Show(true);
		}
	}

	for (FSlateCanvasSceneEntry& SceneEntry : SceneEntries)
	{
		Private::ReleaseCanvasDrawer(MoveTemp(SceneEntry.Instance.CanvasDrawer));
	}
	Private::ReleaseCanvasDrawer(MoveTemp(PreviewInstance.CanvasDrawer));
	Private::ReleaseEraseMask(MoveTemp(EraseMask));
}

void SSlateCanvasImpl::Construct(const FArguments& InArgs)
{
	PreviewInstance.CanvasDrawer = MakeShared<FSlatePreviewCanvasDrawer>();
	EraseMask = MakeShared<FSlateEraseMask>();

	VisitScenesDelegate  = InArgs._VisitScenes;
	OnModifyScenes       = InArgs._OnModifyScenes;
	OnBeginMoveSelection = InArgs._OnBeginMoveSelection;
	OnEndMoveSelection   = InArgs._OnEndMoveSelection;
	DesiredSize          = InArgs._DesiredSize;
	SizeMode             = InArgs._SizeMode;
	ViewBoxAttribute     = InArgs._ViewBox;
	ViewRect             = InArgs._ViewRect;
	SelectionColor       = InArgs._SelectionColor;
	bCacheScene          = InArgs._CacheScene;

	ResetDrawOrder();

	// Registered once the canvas is in a window, before any press, as attaching the stylus during a pen contact makes Windows drop the end of that contact
	if (FSlateApplication::IsInitialized())
	{
		StylusRegistrationHandle = FSlateApplication::Get().OnPreTick().AddSPLambda(this,
			[this](float)
			{
				if (StylusProcessor.EnsureRegistered())
				{
					FSlateApplication::Get().OnPreTick().Remove(StylusRegistrationHandle);
					StylusRegistrationHandle.Reset();
				}
			});
	}
}

void SSlateCanvasImpl::SetCinematicMode(bool bInCinematicMode)
{
	bCinematicMode = bInCinematicMode;
}

void SSlateCanvasImpl::SetCurrentTool(FSlateTool&& InTool)
{
	if (CurrentTool.IsActive())
	{
		ResetPreviewScene();
		CurrentTool.End(MakeToolContext());
	}
	CurrentTool = MoveTemp(InTool);
}

void SSlateCanvasImpl::SetToolBrushStyle(FBrushStyle InBrushStyle)
{
	BrushStyle = MoveTemp(InBrushStyle);
}

void SSlateCanvasImpl::RemoveSelectedPrimitives()
{
	if (SelectedIds.IsEmpty())
	{
		return;
	}

	ModifyScenes(LOCTEXT("RemoveSelected", "Remove Selected"),
		[&SelectedIds=SelectedIds](FDoodleScene& InScene)
		{
			return RemovePrimitives(InScene, SelectedIds);
		});

	SetSelectedPrimitives(TSet<FGuid>());
}

void SSlateCanvasImpl::RefreshScenes()
{
	bool bScenesChanged = false;

	TArray<FSlateCanvasSceneEntry> PreviousEntries = MoveTemp(SceneEntries);
	SceneEntries.Reset();

	if (VisitScenesDelegate.IsBound())
	{
		VisitScenesDelegate.Execute(
			[this, &PreviousEntries, &bScenesChanged](const FSlateCanvasScene& InScene)
			{
				if (!InScene.SceneObject.ResolveObjectPtr())
				{
					return;
				}

				FSlateCanvasSceneEntry SceneEntry;

				const int32 PreviousIndex = Algo::IndexOfByPredicate(PreviousEntries,
					[&InScene](const FSlateCanvasSceneEntry& InEntry)
					{
						return InEntry.CanvasScene.SceneObject == InScene.SceneObject;
					});

				if (PreviousIndex != INDEX_NONE)
				{
					SceneEntry = MoveTemp(PreviousEntries[PreviousIndex]);
					PreviousEntries.RemoveAtSwap(PreviousIndex, EAllowShrinking::No);
				}
				else
				{
					SceneEntry.Instance.CanvasDrawer = MakeShared<FSlateCanvasDrawer>();
					bScenesChanged = true;
				}

				const bool bActive = InScene.bActive;
				bScenesChanged |= SceneEntry.bActive != bActive;

				SceneEntry.CanvasScene = InScene;
				SceneEntry.bActive = bActive;

				SceneEntries.Add(MoveTemp(SceneEntry));
			});
	}

	bScenesChanged |= !PreviousEntries.IsEmpty();

	for (FSlateCanvasSceneEntry& RemovedEntry : PreviousEntries)
	{
		Private::ReleaseCanvasDrawer(MoveTemp(RemovedEntry.Instance.CanvasDrawer));
	}

	if (bScenesChanged && !SelectedIds.IsEmpty())
	{
		SetSelectedPrimitives(TSet<FGuid>());
	}
}

void SSlateCanvasImpl::ResetDrawOrder()
{
	RefreshScenes();

	CurrentDrawOrder = 0;

	for (const FSlateCanvasSceneEntry& SceneEntry : SceneEntries)
	{
		if (!SceneEntry.CanvasScene.bActive)
		{
			continue;
		}

		const UDoodleSceneObject* const SceneObject = SceneEntry.CanvasScene.SceneObject.ResolveObjectPtr();
		if (!SceneObject)
		{
			continue;
		}

		const FDoodleScene& Scene = SceneObject->GetScene();
		if (GetPrimitiveCount(Scene) == 0)
		{
			continue;
		}

		ForEachPrimitiveDescs(Scene,
			[&CurrentDrawOrder=CurrentDrawOrder](const FDoodlePrimitiveDescs& InDescs)
			{
				for (uint32 DrawOrder : InDescs.GetDrawOrders())
				{
					CurrentDrawOrder = FMath::Max(CurrentDrawOrder, DrawOrder);
				}
			});
	}
}

FDoodleScene& SSlateCanvasImpl::GetPreviewScene()
{
	return PreviewScene;
}

FPrimitiveDesc SSlateCanvasImpl::CreatePrimitiveDesc()
{
	FPrimitiveDesc PrimitiveDesc;
	PrimitiveDesc.DrawOrder = ++CurrentDrawOrder;
	return PrimitiveDesc;
}

FBrushStyle SSlateCanvasImpl::GetBrushStyle() const
{
	return BrushStyle;
}

void SSlateCanvasImpl::ModifyScenes(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc)
{
	OnModifyScenes.ExecuteIfBound(MoveTemp(InDescription), InFunc);
}

const TSet<FGuid>& SSlateCanvasImpl::GetSelectedPrimitives() const
{
	return SelectedIds;
}

void SSlateCanvasImpl::SetSelectedPrimitives(TSet<FGuid> InPrimitiveIds)
{
	SelectedIds = MoveTemp(InPrimitiveIds);
	++SelectionChangeCount;

	for (FSlateCanvasSceneEntry& SceneEntry : SceneEntries)
	{
		Private::UpdateSelectedPrimitives(SceneEntry.Instance, SelectedIds);
	}
}

uint32 SSlateCanvasImpl::GetSelectionChangeCount() const
{
	return SelectionChangeCount;
}

FBox2f SSlateCanvasImpl::GetSelectionBox() const
{
	FBox2f SelectionBox(ForceInit);

	for (const FSlateCanvasSceneEntry& SceneEntry : SceneEntries)
	{
		if (SceneEntry.bActive && SceneEntry.Instance.SelectionBoundingBox.bIsValid)
		{
			SelectionBox += Private::GeometryBoxToLocal(SceneEntry.Instance.DrawParams, SceneEntry.Instance.SelectionBoundingBox);
		}
	}

	return SelectionBox;
}

void SSlateCanvasImpl::ForEachPrimitiveOverlapping(const FBox2f& InLocalBox, TFunctionRef<bool(const FGuid&)> InFunc, const FGeometryOverlapOptions& InOptions) const
{
	// Reverse order so that the topmost scene is hit first, matching the reverse draw order within a scene
	for (const FSlateCanvasSceneEntry& SceneEntry : ReverseIterate(SceneEntries))
	{
		if (!SceneEntry.bActive)
		{
			continue;
		}

		bool bContinue = true;

		ForEachOverlappingPrimitive(*SceneEntry.Instance.GeometryScene
			, *SceneEntry.Instance.GeometryErase
			, SceneEntry.Instance.GeometryPlacement
			, SceneEntry.Instance.GeometryPrimitives
			, Private::LocalBoxToGeometry(SceneEntry.Instance.DrawParams, InLocalBox)
			, [&InFunc, &bContinue](const FGuid& InPrimitiveId)->bool
			{
				bContinue = InFunc(InPrimitiveId);
				return bContinue;
			}
			, InOptions);

		if (!bContinue)
		{
			break;
		}
	}
}

FViewTransform SSlateCanvasImpl::GetViewTransform() const
{
	return MakeViewTransform(GetPaintSpaceGeometry());
}

void SSlateCanvasImpl::BeginMoveSelection()
{
	OnBeginMoveSelection.ExecuteIfBound();
}

void SSlateCanvasImpl::EndMoveSelection()
{
	OnEndMoveSelection.ExecuteIfBound();
}

void SSlateCanvasImpl::UpdateEraseMaskPath(int32 InFirstChangedPoint, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InRadii, const FEraserStyle& InStyle)
{
	if (!ensureMsgf(InRadii.Num() == InPoints.Num(), TEXT("Tried to hide a path of %d points with %d radii"), InPoints.Num(), InRadii.Num()))
	{
		return;
	}

	TArray<FSlateEraseMaskPoint> Points;
	Points.Reserve(InPoints.Num());
	for (int32 PointIndex = 0; PointIndex < InPoints.Num(); ++PointIndex)
	{
		Points.Add(FSlateEraseMaskPoint
			{
				.Position = InPoints[PointIndex],
				.Radius = InRadii[PointIndex],
			});
	}

	ENQUEUE_RENDER_COMMAND(DoodleSlateEraseMaskUpdate)(
		[EraseMask=EraseMask, InFirstChangedPoint, Points=MoveTemp(Points), Style=InStyle](FRHICommandListImmediate& RHICmdList)
		{
			EraseMask->UpdatePath_RenderThread(InFirstChangedPoint, Points, Style);
		});
}

void SSlateCanvasImpl::ClearEraseMask()
{
	ENQUEUE_RENDER_COMMAND(DoodleSlateEraseMaskClear)(
		[EraseMask=EraseMask](FRHICommandListImmediate& RHICmdList)
		{
			EraseMask->Clear_RenderThread();
		});
}

void SSlateCanvasImpl::Tick(const FGeometry& InAllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	Super::Tick(InAllottedGeometry, InCurrentTime, InDeltaTime);
	RefreshScenes();
	StylusProcessor.Poll();

	// Force slate to query the cursor on its next tick when throttle state changed
	if (Private::ShouldThrottle() != bThrottled)
	{
		bThrottled = !bThrottled;
		FSlateApplication::Get().OnCursorSet();
	}

	UpdateOSCursorVisibility();
}

int32 SSlateCanvasImpl::OnPaint(const FPaintArgs& InArgs
	, const FGeometry& InAllottedGeometry
	, const FSlateRect& InCullingRect
	, FSlateWindowElementList& OutDrawElements
	, int32 InLayerId
	, const FWidgetStyle& InWidgetStyle
	, bool bInParentEnabled) const
{
	const FSlateSceneDrawParams DrawParams = MakeDrawParams(InAllottedGeometry, InCullingRect);
	const FViewBox ViewBox = GetViewBox();

	PlaceEraseMask(InAllottedGeometry, DrawParams);

	for (FSlateCanvasSceneEntry& SceneEntry : SceneEntries)
	{
		const UDoodleSceneObject* const SceneObject = SceneEntry.CanvasScene.SceneObject.ResolveObjectPtr();
		if (!SceneObject || FMath::IsNearlyZero(SceneObject->GetGlobalOpacity()))
		{
			// Only the scenes drawn keep a cache
			if (SceneEntry.bDrawn)
			{
				Private::ReleaseSceneCache(SceneEntry.Instance);
				SceneEntry.bDrawn = false;
			}
			continue;
		}

		SceneEntry.bDrawn = true;

		FSlateSceneDrawParams SceneDrawParams = DrawParams;
		SceneDrawParams.GlobalOpacity = SceneObject->GetGlobalOpacity();

		FGeometryOptions GeometryOptions;
		const Private::EGeometryUpdate GeometryUpdate = Private::PaintSceneInstance(OutDrawElements, SceneEntry.Instance, SceneObject->GetScene(), ViewBox, SceneDrawParams, GeometryOptions, ++InLayerId);

		// The selection indexes into the geometry scene, so it only stays valid for the geometry scene it was taken against
		if (GeometryUpdate == Private::EGeometryUpdate::Rebuilt)
		{
			Private::UpdateSelectedPrimitives(SceneEntry.Instance, SelectedIds);
		}
		else if (GeometryUpdate == Private::EGeometryUpdate::Placed)
		{
			Private::UpdateSelectionBoundingBox(SceneEntry.Instance);
		}

		// Erasing only changes the active scenes, so only they are hidden by the erase mask
		if (SceneEntry.bActive != SceneEntry.bHasEraseMask)
		{
			SceneEntry.bHasEraseMask = SceneEntry.bActive;
			Private::SetSceneEraseMask(SceneEntry.Instance, SceneEntry.bActive ? EraseMask : TSharedPtr<FSlateEraseMask>());
		}
	}

	// Paint selection box if valid
	if (DrawParams.bDrawSelectionOutline)
	{
		const FBox2f SelectionBox = GetSelectionBox();
		if (SelectionBox.bIsValid)
		{
			Private::PaintSelectionBox(SelectionBox, DrawParams, InAllottedGeometry, OutDrawElements, ++InLayerId);
		}
	}

	if (CurrentTool.IsActive())
	{
		FGeometryOptions GeometryOptions;
		GeometryOptions.bPreview = true;
		Private::PaintSceneInstance(OutDrawElements, PreviewInstance, PreviewScene, ViewBox, DrawParams, GeometryOptions, ++InLayerId);
	}

	if (!bCinematicMode)
	{
		InLayerId = CurrentTool.Paint(MakeToolPaintArgs(InAllottedGeometry, OutDrawElements, ++InLayerId));
	}

	return InLayerId;
}

FVector2D SSlateCanvasImpl::ComputeDesiredSize(float InLayoutScaleMultiplier) const
{
	if (DesiredSize.IsSet())
	{
		return FVector2D(DesiredSize.Get());
	}
	return FVector2D(GetViewBox().Size);
}

FReply SSlateCanvasImpl::OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	StylusProcessor.EnsureRegistered();

	UpdateCursorPosition(InGeometry, InMouseEvent);

	StylusProcessor.Poll();

	// The packet stream drives the tool, and may have already closed the stroke of a quick tap. Only capture mouse.
	if (StylusProcessor.MatchMousePress())
	{
		return FReply::Handled().CaptureMouse(SharedThis(this)).PreventThrottling();
	}

	if (CurrentTool.IsActive())
	{
		return FReply::Unhandled();
	}

	ResetPrimitives(PreviewScene);

	CurrentTool.Start(MakeToolContext(InGeometry, InMouseEvent));

	return FReply::Handled().CaptureMouse(SharedThis(this)).PreventThrottling();
}

FReply SSlateCanvasImpl::OnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return OnMouseButtonDown(InGeometry, InMouseEvent);
}

void SSlateCanvasImpl::OnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::OnMouseEnter(InGeometry, InMouseEvent);

	UpdateCursorPosition(InGeometry, InMouseEvent);
}

FReply SSlateCanvasImpl::OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UpdateCursorPosition(InGeometry, InMouseEvent);

	if (!ShouldProcessMouseEvent(InMouseEvent))
	{
		return FReply::Unhandled();
	}

	StylusProcessor.EnsureRegistered();

	// The packets handle the movement better than mouse move.
	if (StylusProcessor.IsStrokeActive())
	{
		StylusProcessor.Poll();
		return FReply::Handled();
	}

	if (!IsToolDriving(InMouseEvent))
	{
		return FReply::Unhandled();
	}

	CurrentTool.Update(MakeToolContext(InGeometry, InMouseEvent));

	return FReply::Handled();
}

FReply SSlateCanvasImpl::OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	StylusProcessor.Poll();

	// Stylus packet stream closes its own stroke. Only need to release capture.
	if (StylusProcessor.IsStrokeActive())
	{
		return FReply::Handled().ReleaseMouseCapture();
	}

	if (!IsToolDriving(InMouseEvent))
	{
		// A capture without a tool came from the pen, so handle its release
		FReply Reply = HasMouseCapture() ? FReply::Handled() : FReply::Unhandled();
		return Reply.ReleaseMouseCapture();
	}

	UpdateCursorPosition(InGeometry, InMouseEvent);

	FinishStroke(MakeToolContext(InGeometry, InMouseEvent));

	return FReply::Handled().ReleaseMouseCapture();
}

void SSlateCanvasImpl::OnMouseCaptureLost(const FCaptureLostEvent& InCaptureLostEvent)
{
	UpdateOSCursorVisibility();

	// A stylus stroke ends the tool when processing packets.
	if (StylusProcessor.IsStrokeActive())
	{
		return;
	}

	CurrentTool.End(MakeToolContext());
	ResetPrimitives(PreviewScene);
}

FCursorReply SSlateCanvasImpl::OnCursorQuery(const FGeometry& InGeometry, const FPointerEvent& InCursorEvent) const
{
	EMouseCursor::Type CursorQuery = bCinematicMode ? EMouseCursor::Default : CurrentTool.CursorQuery();
	if (CursorQuery == EMouseCursor::None && (!IsCursorOnCanvas() || Private::ShouldThrottle()))
	{
		CursorQuery = EMouseCursor::Default;
	}
	return FCursorReply::Cursor(CursorQuery);
}

bool SSlateCanvasImpl::ShouldProcessMouseEvent(const FPointerEvent& InMouseEvent) const
{
	// Only process mouse events when no mouse has been captured,
	// or if the mouse has been captured that it matches the user and pointer index that captured it.
	return !HasMouseCapture() || HasMouseCaptureByUser(InMouseEvent.GetUserIndex(), InMouseEvent.GetPointerIndex());
}

bool SSlateCanvasImpl::IsToolDriving(const FPointerEvent& InMouseEvent) const
{
	return CurrentTool.IsActive() && HasMouseCaptureByUser(InMouseEvent.GetUserIndex(), InMouseEvent.GetPointerIndex());
}

void SSlateCanvasImpl::FinishStroke(const FSlateToolContext& InContext)
{
	CurrentTool.Commit(InContext);

	if (GetPrimitiveCount(PreviewScene) > 0)
	{
		ModifyScenes(LOCTEXT("DrawOnCanvas", "Draw on Canvas"),
			[This=this](FDoodleScene& InScene)
			{
				FDoodleScene Primitives = This->PreviewScene;
				return AppendPrimitives(InScene, MoveTemp(Primitives));
			});
	}

	ResetPreviewScene();
	CurrentTool.End(InContext);
}

void SSlateCanvasImpl::UpdateCursorPosition(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	CursorPosition = FVector2f(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
	CursorPositionUserIndex = InMouseEvent.GetUserIndex();
	CursorPositionPointerIndex = InMouseEvent.GetPointerIndex();
}

bool SSlateCanvasImpl::IsCursorOnCanvas() const
{
	return IsHovered() || HasMouseCaptureByUser(CursorPositionUserIndex, CursorPositionPointerIndex);
}

void SSlateCanvasImpl::UpdateOSCursorVisibility()
{
	FSlateApplication& SlateApp = FSlateApplication::Get();
	const int32 UserIndex = SlateApp.GetUserIndexForMouse();

	const bool bHideOSCursor = HasMouseCaptureByUser(UserIndex) && !HasMouseCaptureByUser(UserIndex, static_cast<int32>(FSlateApplication::CursorPointerIndex));
	if (bHideOSCursor == bOSCursorHidden)
	{
		return;
	}

	const TSharedPtr<ICursor> PlatformCursor = SlateApp.GetPlatformCursor();
	if (!PlatformCursor.IsValid())
	{
		return;
	}

	PlatformCursor->Show(!bHideOSCursor);
	bOSCursorHidden = bHideOSCursor;

	if (!bHideOSCursor)
	{
		// Slate keeps the arrow it picked during the stroke until it queries the cursor again
		SlateApp.OnCursorSet();
	}
}

ESizeMode SSlateCanvasImpl::GetSizeMode() const
{
	return SizeMode.Get(ESizeMode::Stretch);
}

FViewBox SSlateCanvasImpl::GetViewBox() const
{
	return ViewBoxAttribute.Get(GetDefaultViewBox());
}

FViewport SSlateCanvasImpl::MakeViewport(const FGeometry& InGeometry) const
{
	const FVector2f LocalSize(InGeometry.GetLocalSize());

	const TOptional<FViewRect> Rect = ViewRect.Get(TOptional<FViewRect>());
	if (!Rect.IsSet())
	{
		return { .Position = FVector2f::ZeroVector, .Size = LocalSize };
	}

	return { .Position = Rect->Position * LocalSize, .Size = Rect->Size * LocalSize };
}

FViewTransform SSlateCanvasImpl::MakeViewTransform(const FGeometry& InGeometry) const
{
	return FViewTransform({
		.ViewBox  = GetViewBox(),
		.Viewport = MakeViewport(InGeometry),
		.SizeMode = GetSizeMode(),
	});
}

FSlateToolContext SSlateCanvasImpl::MakeToolContext()
{
	return FSlateToolContext
		{
			.Canvas = *this,
			.ModifierKeys = FSlateApplication::Get().GetModifierKeys(),
		};
}

FSlateToolContext SSlateCanvasImpl::MakeToolContext(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FViewTransform ViewTransform = MakeViewTransform(InGeometry);
	const FVector2f LocalPoint = FVector2f(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
	const FVector2f LocalDelta = FVector2f(InGeometry.GetAccumulatedRenderTransform().Inverse().TransformVector(InMouseEvent.GetCursorDelta()));

	return FSlateToolContext
		{
			.Canvas = *this,
			.Point = ViewTransform.InverseTransformPoint(LocalPoint),
			.CanvasPoint = LocalPoint,
			.Delta = ViewTransform.InverseTransformVector(LocalDelta),
			.ModifierKeys = InMouseEvent.GetModifierKeys(),
		};
}

FSlateToolPaintArgs SSlateCanvasImpl::MakeToolPaintArgs(const FGeometry& InAllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 InLayerId) const
{
	// The OS cursor is shown instead while the engine is throttled
	const bool bPaintCursor = IsCursorOnCanvas() && !Private::ShouldThrottle();

	return FSlateToolPaintArgs
		{
			.Canvas = *this,
			.AllottedGeometry = InAllottedGeometry,
			.DrawElements = OutDrawElements,
			.ViewTransform = MakeViewTransform(InAllottedGeometry),
			.CursorPosition = bPaintCursor ? TOptional<FVector2f>(CursorPosition) : TOptional<FVector2f>(),
			.LayerId = InLayerId
		};
}

FSlateSceneDrawParams SSlateCanvasImpl::MakeDrawParams(const FGeometry& InGeometry, const FSlateRect& InCullingRect) const
{
	const FSlateRect LayoutRect  = InGeometry.GetLayoutBoundingRect();
	const FSlateRect ClippedRect = LayoutRect.IntersectionWith(InCullingRect);

	FSlateSceneDrawParams DrawParams;

	DrawParams.CanvasRect = FIntRect(
		FMath::FloorToInt(LayoutRect.Left),
		FMath::FloorToInt(LayoutRect.Top),
		FMath::FloorToInt(LayoutRect.Right),
		FMath::FloorToInt(LayoutRect.Bottom));

	DrawParams.ClippingRect = FIntRect(
		FMath::TruncToInt(FMath::Max(0.f, ClippedRect.Left)),
		FMath::TruncToInt(FMath::Max(0.f, ClippedRect.Top)),
		FMath::TruncToInt(FMath::Max(0.f, ClippedRect.Right)),
		FMath::TruncToInt(FMath::Max(0.f, ClippedRect.Bottom)));

	DrawParams.Viewport = MakeViewport(InGeometry);
	DrawParams.SizeMode = GetSizeMode();
	DrawParams.DPIScale = InGeometry.Scale;

	DrawParams.SelectionOutlineColor = SelectionColor.Get(FStyleColors::Select.GetSpecifiedColor());
	DrawParams.SelectionOutlineThickness = 1;
	DrawParams.bDrawSelectionOutline = !bCinematicMode;
	DrawParams.bCacheScene = bCacheScene;
	return DrawParams;
}

void SSlateCanvasImpl::PlaceEraseMask(const FGeometry& InAllottedGeometry, const FSlateSceneDrawParams& InDrawParams) const
{
	const FViewTransform ViewTransform = MakeViewTransform(InAllottedGeometry);
	const FVector2f LocalOrigin = ViewTransform.TransformPoint(FVector2f::ZeroVector);

	const FSlateEraseMaskPlacement Placement
		{
			.PointScale = (ViewTransform.TransformPoint(FVector2f::UnitVector) - LocalOrigin) * InDrawParams.DPIScale,
			.PointOffset = FVector2f(InDrawParams.CanvasRect.Min) + LocalOrigin * InDrawParams.DPIScale,
			.RadiusScale = ViewTransform.TransformScalar(1.f) * InDrawParams.DPIScale,
		};

	if (EraseMaskPlacement.IsSet() && *EraseMaskPlacement == Placement)
	{
		return;
	}

	EraseMaskPlacement = Placement;

	ENQUEUE_RENDER_COMMAND(DoodleSlateEraseMaskPlacementUpdate)(
		[EraseMask=EraseMask, Placement](FRHICommandListImmediate& RHICmdList)
		{
			EraseMask->SetPlacement_RenderThread(Placement);
		});
}

void SSlateCanvasImpl::ResetPreviewScene()
{
	PreviewScene = FDoodleScene();
	PreviewScene.MarkDirty();
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
