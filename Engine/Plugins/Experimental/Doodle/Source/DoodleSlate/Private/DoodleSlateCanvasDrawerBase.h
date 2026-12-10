// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleSlateCanvasDrawerFunctions.h"
#include "DoodleSlateSceneDrawParams.h"
#include "Geometry/DoodleGeoScene.h"
#include "Math/TransformCalculus2D.h"
#include "Rendering/RenderingCommon.h"
#include "Templates/SharedPointer.h"

class FRHICommandListBase;

namespace UE::Doodle
{

class FSlateEraseMask;

/** Scene and draw parameters shared by the canvas drawers, so a caller can hold any drawer through this class rather than be templated on it. */
class FSlateCanvasDrawerBase : public ICustomSlateElement, public TSharedFromThis<FSlateCanvasDrawerBase>
{
public:
	FSlateCanvasDrawerBase();

	/** Sets how the next draw should be performed */
	void SetDrawParams_RenderThread(FSlateSceneDrawParams InDrawParams);

	/**
	 * Sets the geometry to draw from here on, with the transforms placing each of its primitives. Ignored while a draw is reading the current scene.
	 * The geometry scene set from here must be immutable after this call.
	 */
	void SetGeometryScene_RenderThread(TSharedRef<const FGeometryScene> InGeometryScene, TArray<FTransform2f> InPrimitiveTransforms);

	/** Sets the transforms placing each primitive of the current geometry scene, for when only the placement of the primitives changed */
	void SetPrimitiveTransforms_RenderThread(TArray<FTransform2f> InPrimitiveTransforms);

	/**
	 * Sets the erase data of the geometry scene to draw from here on. Ignored while a draw is reading the current scene.
	 * The erase data set from here must be immutable after this call.
	 */
	void SetGeometryErase_RenderThread(TSharedRef<const FGeometrySceneErase> InGeometryErase);

	/** Sets which of the geometry primitives draw as selected. */
	virtual void SetSelectedPrimitives_RenderThread(TArray<int32> InSelectedPrimitives)
	{
	}

	/** Releases the scene as last drawn, if the drawer keeps it. */
	virtual void ReleaseSceneCache_RenderThread()
	{
	}

	/** Sets the erase mask that hides parts of the primitives, or null for none. Ignored by drawers that don't support it. */
	virtual void SetEraseMask_RenderThread(TSharedPtr<FSlateEraseMask> InEraseMask)
	{
	}

protected:
	/** Gets the GPU copy of each chunk of the geometry scene. A chunk without triangles has invalid buffers. */
	TSharedRef<const TArray<FGeometryChunkBuffers>> GetGeometrySceneBuffers_RenderThread(FRHICommandListBase& InRHICmdList);

	/** Gets the GPU copy of the primitive transforms, uploading them on the first draw after they were set. */
	const FShaderResourceViewRHIRef& GetPrimitiveTransformsBuffer_RenderThread(FRHICommandListBase& InRHICmdList);

	/** Gets the GPU copy of the erase data. Invalid when nothing is erased. */
	const FGeometryEraseBuffers& GetGeometryEraseBuffers_RenderThread(FRHICommandListBase& InRHICmdList);

	/** Render thread copy of how the draw should be performed */
	FSlateSceneDrawParams DrawParams;

	/** Immutable ref to the geometry scene to draw. */
	TSharedRef<const FGeometryScene> GeometryScene;

	/** Render thread copy of the transform placing each primitive of the geometry scene */
	TArray<FTransform2f> PrimitiveTransforms;

	/** Immutable ref to the erase data of the geometry scene. */
	TSharedRef<const FGeometrySceneErase> GeometryErase;

	/** Set to true while geometry scene is being accessed */
	bool bGeometrySceneGuard = false;

	/** Changes each time the scene, its transforms, its erase data or the draw params are set */
	uint32 DrawChangeId = 0;

private:
	/** GPU copy of each chunk of the geometry scene. A chunk new to the scene stays invalid until the first draw of the scene uploads it. */
	TSharedRef<TArray<FGeometryChunkBuffers>> ChunkBuffers;

	/** True if the first draw of the current scene uploaded its new chunks */
	bool bChunkBuffersUploaded = false;

	/** GPU copy of the primitive transforms, invalid until the first draw after they were set uploads them */
	FShaderResourceViewRHIRef PrimitiveTransformsBuffer;

	/** GPU copy of the erase data. Invalid until uploaded, or when nothing is erased. */
	FGeometryEraseBuffers GeometryEraseBuffers;

	/** Whether the current erase data was uploaded, whether or not it erases anything */
	bool bGeometryEraseUploaded = false;
};

} // UE::Doodle
