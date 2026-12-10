// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ImageViewers/ViewportImageViewer.h"

#include "HAL/CriticalSection.h"

class FSceneViewport;

namespace UE::MediaViewer::Private
{

class FSceneViewportImageViewer : public FViewportImageViewer
{
public:
	FSceneViewportImageViewer(const TSharedPtr<FSceneViewport>& InViewport, const FText& InName);
	FSceneViewportImageViewer(const FGuid& InId, const TSharedPtr<FSceneViewport>& InViewport, const FText& InDisplayName);

protected:
	/** Game thread only. The render thread reads the viewport through GetViewport. */
	void SetViewport(const TSharedPtr<FSceneViewport>& InViewport);

	//~ Begin FViewportImageViewer
	virtual TSharedPtr<FViewport> GetViewport() const override;
	//~ End FViewportImageViewer

private:
	/**
	 * Private so that the locked accessors are the only way in once the viewer is constructed, both
	 * threads touching it: the game thread replaces it when a viewer re-acquires a viewport whose tab was
	 * reopened, while the render thread pins it once a frame. A thread-safe TWeakPtr makes its reference
	 * counts atomic, not the assignment against a concurrent Pin.
	 */
	TWeakPtr<FSceneViewport> ViewportWeak;
	mutable FRWLock ViewportLock;
};

} // UE::MediaViewer::Private
