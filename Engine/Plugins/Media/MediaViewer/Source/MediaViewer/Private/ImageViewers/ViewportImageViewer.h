// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ImageViewer/IMediaImageViewerFactory.h"
#include "ImageViewer/MediaImageViewer.h"

#include "ImageViewers/TextureSampleCache.h"
#include "MediaViewerUtils.h"
#include "Templates/SharedPointer.h"

#include <atomic>

#include "ViewportImageViewer.generated.h"

class FTextureRenderTargetResource;
class FViewport;
class UTextureRenderTarget2D;

USTRUCT()
struct FViewportImageViewerSettings
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Material")
	TObjectPtr<UTextureRenderTarget2D> RenderTarget = nullptr;

	/** Will render the viewport every frame. */
	UPROPERTY(EditAnywhere, Category = "Material")
	bool bRealTime = true;
};

namespace UE::MediaViewer::Private
{

class FViewportImageViewer : public FMediaImageViewer
{
public:
	/**
	 * The fewest texels worth rendering in either dimension.
	 *
	 * A render target cannot be created at zero size and a collapsed pane reports one, so everything that
	 * builds something for a viewport measures it against this first. The copy measures the RDG extents it
	 * is handed as well, being the one step reached without a fresh measurement.
	 */
	static constexpr int32 MinRenderDimension = 3;

	FViewportImageViewer(const FMediaImageViewerInfo& InImageInfo);

	virtual ~FViewportImageViewer() override;

	//~ Begin FMediaImageViewer
	virtual bool IsValid() const override;
	virtual TOptional<TVariant<FColor, FLinearColor>> GetPixelColor(const FIntPoint& InPixelCoords, int32 InMipLevel) const override;
	virtual TSharedPtr<FStructOnScope> GetCustomSettingsOnScope() const override;
	virtual void OnMirrored() override;
	//~ End FMediaImageViewer

	//~ Begin FGCObject
	virtual FString GetReferencerName() const override;
	virtual void AddReferencedObjects(FReferenceCollector& InCollector) override;
	//~ End FGCObject

	//~ Begin FNotifyHook
	virtual void NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent, FProperty* InPropertyThatChanged) override;
	//~ End FNotifyHook

protected:
	enum class ERenderState : uint8
	{
		NotRendered,
		RenderQueued,
		Invalidated
	};

	/**
	 * Copies the viewport into the render target on the render thread.
	 *
	 * The game thread may close the viewport's tab meanwhile, so the command takes its own reference and
	 * holds it until it has read from it. Anything else using the viewport asynchronously must do the same.
	 */
	static void RenderViewport(const TSharedRef<FViewport>& InViewport, TNotNull<UTextureRenderTarget2D*> InRenderTarget,
		FRenderComplete InRenderComplete);

	/**
	 * Grows or shrinks the render target to match the viewport.
	 *
	 * Game thread only, and only for a viewport worth rendering - both asserted. ResizeTarget writes the
	 * render target's UObject properties and can recreate its render resource.
	 */
	static void ResizeRenderTargetToViewport(const TSharedRef<FViewport>& InViewport, TNotNull<UTextureRenderTarget2D*> InRenderTarget);

	FViewportImageViewerSettings ViewportSettings;
	TSharedPtr<FTextureSampleCache> SampleCache;

	/**
	 * How far the current render has got.
	 *
	 * Atomic because both threads write it. Ordering matters beyond that: the reset a failed copy performs
	 * is what makes a viewer which is not realtime ask again, so the copy is marked queued before it is
	 * queued rather than after, where the write announcing it could undo that reset.
	 */
	std::atomic<ERenderState> RenderState;

	/** Game thread only, set once for the viewer's life. CreateBrush asserts it has not happened yet. */
	bool bOnEndFrameRTBindRequested;

	/** Pinned, because callers on the render thread have to keep the viewport alive while they use it. */
	virtual TSharedPtr<FViewport> GetViewport() const = 0;

	/**
	 * Creates the render target, brush and sample cache from the viewport's current size.
	 *
	 * Game thread only, and only before the bind to OnEndFrameRT has been asked for, since it writes what
	 * the render thread then reads every frame. Both are asserted. Leaves the brush unset for a viewport
	 * too small to build for, and PaintImage calls this again while that lasts.
	 */
	void CreateBrush();

	void RequestRender(bool bInResizeTargetToViewport);

	void ConditionallyRequestRender();

	void OnRenderComplete(bool bInSuccess);

	void CompleteRender(bool bInSuccess);

	//~ Begin FMediaImageViewer
	virtual void PaintImage(FMediaImageSlatePaintParams& InPaintParams, const FMediaImageSlatePaintGeometry& InPaintGeometry) override;
	//~ End FMediaImageViewer
};

} // UE::MediaViewer::Private
