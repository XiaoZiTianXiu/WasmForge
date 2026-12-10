// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImageViewers/ViewportImageViewer.h"

#include "Async/Async.h"
#include "Brushes/SlateImageBrush.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GlobalShader.h"
#include "Math/Vector2D.h"
#include "MediaViewerUtils.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "Misc/TVariant.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "TextureResource.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ViewportImageViewer)

namespace UE::MediaViewer::Private
{

namespace
{
	/**
	 * Keeps something referenced until the game thread runs again.
	 *
	 * AddSP and CreateSP pin their object for the duration of the call, so a delegate invoked on the render
	 * thread performs the final release whenever the game thread drops the last other reference in that
	 * window - and neither the viewer, an FGCObject owning a game-thread-only sample cache, nor the
	 * viewport may be destroyed off the game thread.
	 *
	 * Not an absolute guarantee: nothing orders this release against the render thread's own, so a game
	 * thread that runs this task and drops its last reference before the delegate lets go still leaves the
	 * render thread holding the last one. Closing that would mean routing every viewer's destruction
	 * through the game thread from the point it is created.
	 */
	template<typename HolderType>
	void ReleaseOnGameThread(HolderType InHolder)
	{
		if (IsInGameThread())
		{
			return;
		}

		AsyncTask(
			ENamedThreads::GameThread,
			[Holder = MoveTemp(InHolder)]() mutable
			{
				Holder.Reset();
			}
		);
	}

	/** One task rather than two, this being the render thread's end-of-frame path. @see ReleaseOnGameThread */
	template<typename FirstHolderType, typename SecondHolderType>
	void ReleaseOnGameThread(FirstHolderType InFirst, SecondHolderType InSecond)
	{
		if (IsInGameThread())
		{
			return;
		}

		AsyncTask(
			ENamedThreads::GameThread,
			[First = MoveTemp(InFirst), Second = MoveTemp(InSecond)]() mutable
			{
				First.Reset();
				Second.Reset();
			}
		);
	}
}

FViewportImageViewer::FViewportImageViewer(const FMediaImageViewerInfo& InImageInfo)
	: FMediaImageViewer(InImageInfo)
	, RenderState(ERenderState::NotRendered)
	, bOnEndFrameRTBindRequested(false)
{
	DrawEffects |= ESlateDrawEffect::InvertAlpha | ESlateDrawEffect::PreMultipliedAlpha | ESlateDrawEffect::NoGamma;
}

FViewportImageViewer::~FViewportImageViewer()
{
	// Not removing bind to FCoreDelegates::OnEndFrameRT here because it can cause threading issues.
	// It will be compacted and removed automatically by the delegate.
}

bool FViewportImageViewer::IsValid() const
{
	return FMediaImageViewer::IsValid() && GetViewport().IsValid();
}

TOptional<TVariant<FColor, FLinearColor>> FViewportImageViewer::GetPixelColor(const FIntPoint& InPixelCoords, int32 InMipLevel) const
{
	if (!SampleCache.IsValid() || !SampleCache->IsValid())
	{
		return {};
	}

	if (InPixelCoords.X < 0 || InPixelCoords.Y < 0)
	{
		SampleCache->Invalidate();
		return {};
	}

	if (InPixelCoords.X >= ImageInfo.Size.X || InPixelCoords.Y >= ImageInfo.Size.Y)
	{
		SampleCache->Invalidate();
		return {};
	}

	FIntPoint MirroredPixelCoords = InPixelCoords;

	if (EnumHasAllFlags(static_cast<EMediaImageMirrorPlane>(PaintSettings.MirrorPlanes), EMediaImageMirrorPlane::Horizontal))
	{
		MirroredPixelCoords.X = ImageInfo.Size.X - InPixelCoords.X - 1;
	}

	if (EnumHasAllFlags(static_cast<EMediaImageMirrorPlane>(PaintSettings.MirrorPlanes), EMediaImageMirrorPlane::Vertical))
	{
		MirroredPixelCoords.Y = ImageInfo.Size.Y - InPixelCoords.Y - 1;
	}

	if (const FLinearColor* PixelColor = SampleCache->GetPixelColor(MirroredPixelCoords))
	{
		TVariant<FColor, FLinearColor> PixelColorVariant;
		PixelColorVariant.Set<FLinearColor>(*PixelColor);
		PixelColorVariant.Get<FLinearColor>().A = 1.f - PixelColorVariant.Get<FLinearColor>().A;

		return PixelColorVariant;
	}

	return {};
}

TSharedPtr<FStructOnScope> FViewportImageViewer::GetCustomSettingsOnScope() const
{
	return MakeShared<FStructOnScope>(
		FViewportImageViewerSettings::StaticStruct(), 
		reinterpret_cast<uint8*>(&const_cast<FViewportImageViewerSettings&>(ViewportSettings))
	);
}

void FViewportImageViewer::PaintImage(FMediaImageSlatePaintParams& InPaintParams, const FMediaImageSlatePaintGeometry& InPaintGeometry)
{
	// Deferred when the viewport had no size to render at construction.
	if (!Brush.IsValid())
	{
		CreateBrush();
	}

	// Keep asking while the bind is outstanding, or a non-realtime viewer that deferred its brush never
	// asks again.
	if (RenderState == ERenderState::NotRendered || ViewportSettings.bRealTime || !bOnEndFrameRTBindRequested)
	{
		RequestRender(/* Update render target size */ true);
	}

	FMediaImageViewer::PaintImage(InPaintParams, InPaintGeometry);
}

FString FViewportImageViewer::GetReferencerName() const
{
	static const FString ReferencerName = TEXT("FViewportImageViewer");
	return ReferencerName;
}

void FViewportImageViewer::AddReferencedObjects(FReferenceCollector& InCollector)
{
	FMediaImageViewer::AddReferencedObjects(InCollector);

	InCollector.AddPropertyReferencesWithStructARO(
		FViewportImageViewerSettings::StaticStruct(),
		&ViewportSettings
	);
}

void FViewportImageViewer::NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent, FProperty* InPropertyThatChanged)
{
	FMediaImageViewer::NotifyPostChange(InPropertyChangedEvent, InPropertyThatChanged);

	if (InPropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(FMediaImagePaintSettings, MirrorPlanes))
	{
		OnMirrored();
	}
}

void FViewportImageViewer::OnMirrored()
{
	if (SampleCache.IsValid())
	{
		SampleCache->Invalidate();
	}
}

void FViewportImageViewer::CreateBrush()
{
	// Assigns what the render thread reads once this viewer is published to it.
	check(IsInGameThread());
	checkf(!bOnEndFrameRTBindRequested, TEXT("CreateBrush cannot run once the bind to OnEndFrameRT has been asked for."));

	TSharedPtr<FViewport> Viewport = GetViewport();

	if (!Viewport.IsValid())
	{
		return;
	}

	const FIntPoint ViewportSize = Viewport->GetSizeXY();

	// Leave the brush unset rather than asserting inside InitAutoFormat. Painting skips an unset brush and
	// PaintImage retries once the viewport has a size.
	if (ViewportSize.X < MinRenderDimension || ViewportSize.Y < MinRenderDimension)
	{
		return;
	}

	ImageInfo.Size = ViewportSize;

	UTextureRenderTarget2D* RenderTarget = FMediaViewerUtils::CreateRenderTarget(ImageInfo.Size, /* Transparent */ false);
	ViewportSettings.RenderTarget = RenderTarget;

	Brush = MakeShared<FSlateImageBrush>(RenderTarget, FVector2D(RenderTarget->GetSurfaceWidth(), RenderTarget->GetSurfaceHeight()));

	SampleCache = MakeShared<FTextureSampleCache>(RenderTarget, RenderTarget->GetFormat());
}

void FViewportImageViewer::ResizeRenderTargetToViewport(const TSharedRef<FViewport>& InViewport,
	TNotNull<UTextureRenderTarget2D*> InRenderTarget)
{
	check(IsInGameThread());

	const FIntPoint ViewportSize = InViewport->GetSizeXY();

	// Following a collapsed viewport down would recreate the target at a size CreateBrush would refuse.
	checkf(ViewportSize.X >= MinRenderDimension && ViewportSize.Y >= MinRenderDimension,
		TEXT("ResizeRenderTargetToViewport needs a viewport of at least %d in both dimensions, got %dx%d."),
		MinRenderDimension, ViewportSize.X, ViewportSize.Y);

	if (ViewportSize.X != InRenderTarget->GetSurfaceWidth()
		|| ViewportSize.Y != InRenderTarget->GetSurfaceHeight())
	{
		InRenderTarget->ResizeTarget(ViewportSize.X, ViewportSize.Y);
	}
}

void FViewportImageViewer::RenderViewport(const TSharedRef<FViewport>& InViewport, TNotNull<UTextureRenderTarget2D*> InRenderTarget,
	FRenderComplete InRenderComplete)
{
	// References are captured, not the objects: the completion delegate binds weakly, so the render target
	// would otherwise lose its only referencer while this command still had a pointer to it. Only the
	// viewport is handed back, the game thread being the one an FSceneViewport may be destroyed on.
	ENQUEUE_RENDER_COMMAND(CopyViewportRenderTarget)(
		[Viewport = TSharedPtr<FViewport>(InViewport),
			RenderTarget = TStrongObjectPtr<UTextureRenderTarget2D>(InRenderTarget),
			InRenderComplete](FRHICommandListImmediate& InRHICmdList) mutable
		{
			ON_SCOPE_EXIT
			{
				ReleaseOnGameThread(MoveTemp(Viewport));
			};

			FTextureRenderTargetResource* RenderTargetResource = RenderTarget->GetRenderTargetResource();

			if (!RenderTargetResource)
			{
				InRenderComplete.ExecuteIfBound(false);
				return;
			}

			// A viewport has no render thread texture until it is first drawn, and registering a null texture asserts.
			if (!Viewport->GetRenderTargetTexture().IsValid())
			{
				InRenderComplete.ExecuteIfBound(false);
				return;
			}

			FRDGBuilder GraphBuilder(InRHICmdList);

			FRDGTexture* InputTexture = Viewport->GetRenderTargetTexture(GraphBuilder);

			if (!InputTexture)
			{
				InRenderComplete.ExecuteIfBound(false);
				return;
			}

			if (InputTexture->Desc.Extent.X < MinRenderDimension || InputTexture->Desc.Extent.Y < MinRenderDimension)
			{
				InRenderComplete.ExecuteIfBound(false);
				return;
			}

			FRDGTexture* OutputTexture = RenderTargetResource->GetRenderTargetTexture(GraphBuilder);

			if (!OutputTexture)
			{
				InRenderComplete.ExecuteIfBound(false);
				return;
			}

			if (OutputTexture->Desc.Extent.X < MinRenderDimension || OutputTexture->Desc.Extent.Y < MinRenderDimension)
			{
				InRenderComplete.ExecuteIfBound(false);
				return;
			}

			const FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

			AddDrawTexturePass(GraphBuilder, GlobalShaderMap, InputTexture, OutputTexture, FRDGDrawTextureInfo());

			GraphBuilder.Execute();

			InRenderComplete.ExecuteIfBound(true);
		}
	);
}

void FViewportImageViewer::RequestRender(bool bInResizeTargetToViewport)
{
	bInvalidatedMipTexture = true;
	RenderState = ERenderState::Invalidated;

	TSharedPtr<FViewport> Viewport = GetViewport();

	// Matched to the viewport here rather than while the copy is set up, one being a UObject and the other
	// read by widgets on this thread.
	if (bInResizeTargetToViewport && Viewport.IsValid() && ::IsValid(ViewportSettings.RenderTarget))
	{
		const FIntPoint ViewportSize = Viewport->GetSizeXY();

		// A viewport can collapse after its render target exists, maximizing another pane doing it. Keep
		// the last size worth rendering; the copy fails meanwhile and PaintImage asks again.
		if (ViewportSize.X >= MinRenderDimension && ViewportSize.Y >= MinRenderDimension)
		{
			ResizeRenderTargetToViewport(Viewport.ToSharedRef(), TNotNull<UTextureRenderTarget2D*>(ViewportSettings.RenderTarget));

			ImageInfo.Size = ViewportSize;

			// CreateBrush cannot run again to rebuild it, so nothing else would correct its size.
			if (Brush.IsValid())
			{
				Brush->SetImageSize(FVector2D(ViewportSize.X, ViewportSize.Y));
			}
		}
	}

	// Binding publishes this viewer to the render thread, which reads RenderTarget from then on, so stay
	// unbound until CreateBrush has assigned one.
	if (bOnEndFrameRTBindRequested || !::IsValid(ViewportSettings.RenderTarget))
	{
		return;
	}

	bOnEndFrameRTBindRequested = true;

	// OnEndFrameRT is a plain multicast delegate broadcast on the render thread, so adding from the game
	// thread writes the invocation list being walked. Binding from here keeps both on one thread, which is
	// why the destructor leaves the bind in place as well. Other systems still add on the game thread, so
	// this removes the viewer's own race rather than making the delegate safe.
	ENQUEUE_RENDER_COMMAND(BindViewportImageViewerEndFrameRT)(
		[Viewer = TSharedPtr<FViewportImageViewer>(SharedThis(this))](FRHICommandListImmediate&) mutable
		{
			FCoreDelegates::OnEndFrameRT.AddSP(
				Viewer.ToSharedRef(),
				&FViewportImageViewer::ConditionallyRequestRender
			);

			ReleaseOnGameThread(MoveTemp(Viewer));
		}
	);
}

void FViewportImageViewer::ConditionallyRequestRender()
{
	// Both pins are taken on the render thread, so both are handed back on every path out, not only the
	// one that renders. @see ReleaseOnGameThread
	TSharedPtr<FViewportImageViewer> Viewer = SharedThis(this);
	TSharedPtr<FViewport> Viewport;

	ON_SCOPE_EXIT
	{
		ReleaseOnGameThread(MoveTemp(Viewer), MoveTemp(Viewport));
	};

	if (RenderState == ERenderState::RenderQueued)
	{
		return;
	}

	Viewport = GetViewport();

	if (!Viewport.IsValid() || !::IsValid(ViewportSettings.RenderTarget))
	{
		return;
	}

	// Marked before the copy is queued, not after: a render command runs inline when this already is the
	// render thread, so announcing it afterwards could overwrite the reset a failed copy performs and
	// leave the state stuck at RenderQueued.
	RenderState = ERenderState::RenderQueued;

	RenderViewport(
		Viewport.ToSharedRef(),
		TNotNull<UTextureRenderTarget2D*>(ViewportSettings.RenderTarget),
		FRenderComplete::CreateSP(this, &FViewportImageViewer::OnRenderComplete)
	);
}

void FViewportImageViewer::OnRenderComplete(bool bInSuccess)
{
	// The sample cache is game thread only, so the work rides back on the same hop as the reference. The
	// state reset waits for it too, resetting from here racing the write that queued this copy.
	if (IsInGameThread())
	{
		CompleteRender(bInSuccess);
		return;
	}

	AsyncTask(
		ENamedThreads::GameThread,
		[Viewer = TSharedPtr<FViewportImageViewer>(SharedThis(this)), bInSuccess]()
		{
			Viewer->CompleteRender(bInSuccess);
		}
	);
}

void FViewportImageViewer::CompleteRender(bool bInSuccess)
{
	if (bInSuccess)
	{
		if (SampleCache.IsValid())
		{
			SampleCache->MarkDirty();
		}

		return;
	}

	// Nothing was copied, so nothing has been rendered. A viewer that is not realtime would otherwise
	// stay blank for the rest of its life.
	RenderState = ERenderState::NotRendered;
}

} // UE::MediaViewer::Private
