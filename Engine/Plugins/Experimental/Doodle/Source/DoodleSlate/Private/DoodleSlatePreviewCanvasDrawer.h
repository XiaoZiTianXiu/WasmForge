// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleSlateCanvasDrawerBase.h"
#include "Rendering/RenderingCommon.h"

class FRDGTexture;

namespace UE::Doodle
{

/** Draws a scene in 'preview' mode, e.g. the shapes being drawn */
class FSlatePreviewCanvasDrawer : public FSlateCanvasDrawerBase
{
public:
	//~ Begin ICustomSlateElement
	virtual void Draw_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs) override;
	//~ End ICustomSlateElement

private:
	/** Adds a pass drawing every primitive, each blending at most once per sample where its own geometry overlaps */
	void AddPrimitivesPass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColorTexture, uint16 InMSAASampleCount, float InDisplayGamma);

	/** Draws the preview scene in wireframe */
	void AddWireframePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColorTexture, float InDisplayGamma);
};

} // UE::Doodle
