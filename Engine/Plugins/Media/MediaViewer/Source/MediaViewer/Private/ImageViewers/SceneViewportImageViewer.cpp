// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImageViewers/SceneViewportImageViewer.h"

#include "Misc/ScopeRWLock.h"
#include "Slate/SceneViewport.h"

namespace UE::MediaViewer::Private
{

namespace
{
	/**
	 * The size this viewer starts out advertising, which is none unless CreateBrush can build for it.
	 *
	 * A viewer a pixel or two wide advertising a real image size with nothing behind it is worse than one
	 * with no size at all, widgets scaling themselves to an image that does not exist.
	 */
	FIntPoint GetInitialImageSize(const TSharedPtr<FSceneViewport>& InViewport)
	{
		if (!InViewport.IsValid())
		{
			return FIntPoint::ZeroValue;
		}

		// The accessor CreateBrush measures with, so the two cannot disagree.
		const FIntPoint ViewportSize = InViewport->GetSizeXY();

		if (ViewportSize.X < FViewportImageViewer::MinRenderDimension
			|| ViewportSize.Y < FViewportImageViewer::MinRenderDimension)
		{
			return FIntPoint::ZeroValue;
		}

		return ViewportSize;
	}
}

FSceneViewportImageViewer::FSceneViewportImageViewer(const TSharedPtr<FSceneViewport>& InViewport, const FText& InDisplayName)
	: FSceneViewportImageViewer(FGuid::NewGuid(), InViewport, InDisplayName)
{
}

FSceneViewportImageViewer::FSceneViewportImageViewer(const FGuid& InId, const TSharedPtr<FSceneViewport>& InViewport, const FText& InDisplayName)
	: FViewportImageViewer({
		InId,
		GetInitialImageSize(InViewport),
		/* Mip Count */ 1,
		InDisplayName
	})
	, ViewportWeak(InViewport)
{
	CreateBrush();
}

void FSceneViewportImageViewer::SetViewport(const TSharedPtr<FSceneViewport>& InViewport)
{
	check(IsInGameThread());

	FWriteScopeLock WriteLock(ViewportLock);
	ViewportWeak = InViewport;
}

TSharedPtr<FViewport> FSceneViewportImageViewer::GetViewport() const
{
	FReadScopeLock ReadLock(ViewportLock);
	return ViewportWeak.Pin();
}

} // UE::MediaViewer::Private
