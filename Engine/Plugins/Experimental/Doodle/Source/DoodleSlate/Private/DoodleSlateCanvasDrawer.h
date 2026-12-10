// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleSlateCanvasDrawerBase.h"
#include "HAL/Platform.h"
#include "Rendering/RenderingCommon.h"
#include "RendererInterface.h"

class FRDGTexture;

namespace UE::Doodle
{

/** Draws a committed scene, blending every primitive in one pass and outlining the selected ones. */
class FSlateCanvasDrawer : public FSlateCanvasDrawerBase
{
public:
	//~ Begin FSlateCanvasDrawerBase
	virtual void SetSelectedPrimitives_RenderThread(TArray<int32> InSelectedPrimitives) override;
	virtual void ReleaseSceneCache_RenderThread() override;
	virtual void SetEraseMask_RenderThread(TSharedPtr<FSlateEraseMask> InEraseMask) override;
	//~ End FSlateCanvasDrawerBase

	//~ Begin ICustomSlateElement
	virtual void Draw_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs) override;
	//~ End ICustomSlateElement

private:
	/** What the scene cache was drawn with */
	struct FSceneCacheKey
	{
		uint32 DrawChangeId = 0;
		uint16 SampleCount = 0;
		float DisplayGamma = 0.f;

		bool operator==(const FSceneCacheKey&) const = default;
	};

	/** Gets the cache texture the scene draws into, the size of the output. Sets bOutDrawScene to whether the cache was cleared and the scene has to draw into it again. */
	FRDGTexture* GetSceneCache_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs, uint16 InSampleCount, bool& bOutDrawScene);

	/** Adds the passes that outline the selected primitives. Leaves out what the erase mask hides, if one is given. */
	void AddSelectionOutlinePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InOutputTexture, FRDGTexture* InEraseMask, uint16 InMSAASampleCount, float InDisplayGamma);

	/** Render thread copy of the selected geometry primitive indices */
	TArray<int32> SelectedPrimitives;

	/** The scene as last drawn, premultiplied. Invalid when the cache is off. */
	TRefCountPtr<IPooledRenderTarget> SceneCache;

	/** What the scene in SceneCache was drawn with */
	FSceneCacheKey SceneCacheKey;

	/** Hides parts of the scene, or null */
	TSharedPtr<FSlateEraseMask> EraseMask;
};

} // UE::Doodle
