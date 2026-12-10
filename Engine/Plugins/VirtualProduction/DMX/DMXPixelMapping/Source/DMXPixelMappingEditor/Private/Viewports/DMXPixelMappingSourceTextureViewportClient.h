// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewportClient.h"


class SDMXPixelMappingSourceTextureViewport;
class FDMXPixelMappingToolkit;

class FDMXPixelMappingSourceTextureViewportClient
	: public FCommonViewportClient
{
public:
	/** Constructor */
	FDMXPixelMappingSourceTextureViewportClient(const TSharedPtr<FDMXPixelMappingToolkit>& Toolkit, TWeakPtr<SDMXPixelMappingSourceTextureViewport> InViewport);
	
	/** If true, the widget draws the visible rect of the source texture */
	bool IsDrawingVisibleRectOnly() const;

	/** Returns the visible texture size in graph space */
	FBox2D GetVisibleTextureBoxGraphSpace() const;

protected:
	//~ Begin FViewportClient Interface
	virtual void Draw(FViewport* Viewport, FCanvas* Canvas) override;
	virtual bool ShouldDPIScaleSceneCanvas() const override { return bUseDPIScaling; }
	//~ End FViewportClient Interface

	//~ Begin FViewport Interface
	virtual float UpdateViewportClientWindowDPIScale() const override;
	//~ End FViewport Interface

private:
	bool bUseDPIScaling = false;

	TWeakPtr<FDMXPixelMappingToolkit> WeakToolkit;
	TWeakPtr<SDMXPixelMappingSourceTextureViewport> WeakSourceTextureViewport;
};
