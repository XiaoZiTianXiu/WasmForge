// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/IntRect.h"
#include "Math/MathFwd.h"
#include "Math/TransformCalculus2D.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RHIResources.h"
#include "RenderGraphUtils.h"
#include "Templates/SharedPointer.h"

class FBatchedElements;
class FRDGBuilder;
class FRDGTexture;
class FRHIBlendState;
class FRHICommandListBase;
class FRHIDepthStencilState;
class FSceneView;
struct FMeshPassProcessorRenderState;

DECLARE_GPU_STAT_NAMED_EXTERN(DoodleCanvas, TEXT("Doodle Canvas"));

namespace UE::Doodle
{

struct FEraserStyle;
struct FGeometryScene;
struct FGeometrySceneChunk;
struct FGeometrySceneErase;
struct FSlateEraseMaskPlacement;
struct FSlateEraseMaskPoint;
struct FSlateSceneDrawParams;

/** GPU copy of a chunk of a geometry scene */
struct FGeometryChunkBuffers
{
	bool IsValid() const
	{
		return Positions.IsValid() && Colors.IsValid() && PrimitiveIndices.IsValid() && Indices.IsValid();
	}

	/** Vertex positions of the chunk */
	FBufferRHIRef Positions;

	/** Vertex colors of the chunk, parallel to the positions */
	FBufferRHIRef Colors;

	/** Index of each vertex's primitive in the chunk, parallel to the positions */
	FBufferRHIRef PrimitiveIndices;

	/** Triangle indices of the chunk, addressing the chunk's vertices */
	FBufferRHIRef Indices;

	/** Number of vertices in the position and color buffers */
	uint32 NumVertices = 0;
};

/** GPU copy of the erase data of a geometry scene */
struct FGeometryEraseBuffers
{
	bool IsValid() const
	{
		return Grids.IsValid() && GridCells.IsValid() && CellStarts.IsValid() && Entries.IsValid() && Points.IsValid() && Strokes.IsValid();
	}

	FShaderResourceViewRHIRef Grids;
	FShaderResourceViewRHIRef GridCells;
	FShaderResourceViewRHIRef CellStarts;
	FShaderResourceViewRHIRef Entries;
	FShaderResourceViewRHIRef Points;
	FShaderResourceViewRHIRef Strokes;

	/** Number of primitives the grids cover */
	uint32 PrimitiveCount = 0;
};

/** Consecutive triangles to draw from the index buffer of a chunk. */
struct FGeometryIndexRange
{
	/** Index of the chunk whose buffers the range draws from */
	int32 Chunk = 0;

	/** Index in the scene of the chunk's first primitive */
	uint32 PrimitiveIndexOffset = 0;

	/** First index into the chunk's index buffer */
	uint32 StartIndex = 0;

	/** Number of triangles from the first index */
	uint32 NumPrimitives = 0;
};

/** Geometry data for a render pass. */
struct FGeometryDraw
{
	/** Buffers of each chunk of the scene the ranges draw from */
	TSharedPtr<const TArray<FGeometryChunkBuffers>> ChunkBuffers;

	/** Transforms placing each primitive of the scene */
	FShaderResourceViewRHIRef PrimitiveTransforms;

	/** Erase data of the scene, or invalid to draw every primitive whole */
	FGeometryEraseBuffers EraseBuffers;

	/** Erase mask the size of the target that hides parts of the primitives, or null for none */
	FRDGTexture* EraseMask = nullptr;

	/** Triangle ranges to draw. Has to outlive the render pass, so is expected to be allocated by the graph. */
	TConstArrayView<FGeometryIndexRange> Ranges;

	/** Whether every primitive draws in solid white instead of its vertex colors */
	bool bSolidColor = false;

	/** Whether soft and partial erasers, and the soft part of the erase mask, fade the primitives. Otherwise only what they erase fully is hidden. */
	bool bSoftErase = true;
};

/** Pipeline state a geometry pass draws with. */
struct FGeometryRenderState
{
	FRHIBlendState* BlendState = nullptr;
	FRHIDepthStencilState* DepthStencilState = nullptr;

	/** How many primitives get their own depth, so each draws at most once per sample. Ranges must go in primitive order. Use with GetPrimitiveDepthStencilState, or zero for none. */
	int32 DepthPrimitiveCount = 0;
};

/** Gets the MSAA sample count to use */
uint16 GetMSAASampleCount();

/** Determines whether wireframes should be drawn by the drawers instead. */
bool IsDebugWireframeEnabled();

/**
 * Gets the blend state the scene draws with.
 * Alpha is always written, as the output can be read back or composited.
 */
FRHIBlendState* GetSceneBlendState();

/** Gets the depth stencil state that lets each primitive draw at most once per sample. Use with FGeometryRenderState::DepthPrimitiveCount. */
FRHIDepthStencilState* GetPrimitiveDepthStencilState();

/** Creates the scene color a drawer renders into, cleared to transparent. */
FRDGTexture* CreateSceneColor(FRDGBuilder& InGraphBuilder, FRDGTexture* InOutputTexture, uint16 InSampleCount);

/** Allocates the proxy view FBatchedElements draws with */
FSceneView* CreateProxySceneView(FRDGBuilder& InGraphBuilder, const FSlateSceneDrawParams& InDrawParams);

/** Creates the depth stencil a multisampled pass binds, or null when MSAA Sample Count <= 1 */
FRDGTexture* CreateMSAACoverageStencil(FRDGBuilder& InGraphBuilder, FRDGTexture* InTargetTexture, uint16 InMSAASampleCount);

/** Creates the depth target a geometry pass orders its primitives in */
FRDGTexture* CreatePrimitiveDepth(FRDGBuilder& InGraphBuilder, FRDGTexture* InTargetTexture, uint16 InSampleCount);

/** Adds a raster pass drawing the given batched elements into the target. */
void AddBatchedElementsPass_RenderThread(FRDGBuilder& InGraphBuilder
	, FRDGEventName&& InPassName
	, FBatchedElements* InBatchedElements
	, FRDGTexture* InTargetTexture
	, const FMeshPassProcessorRenderState& InRenderState
	, const FSceneView* InView
	, const FSlateSceneDrawParams& InDrawParams
	, float InDisplayGamma);

/** Resolves the multisampled scene color in a pixel shader and composites it over the given output texture, faded by the opacity, in a single pass. The erase mask, if given, hides parts of the scene. */
void AddMSAACompositePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColorMSAA, FRDGTexture* InOutputTexture, const FSlateSceneDrawParams& InDrawParams, float InOpacity, FRDGTexture* InEraseMask = nullptr);

/** Composites the scene color over the given output texture, faded by the opacity. The erase mask, if given, hides parts of the scene. */
void AddCompositePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColor, FRDGTexture* InOutputTexture, const FSlateSceneDrawParams& InDrawParams, float InOpacity, FRDGTexture* InEraseMask = nullptr);

/** Resolves a multisampled single channel mask in a pixel shader, returning the single sampled texture to read it from. */
FRDGTexture* AddMSAAMaskResolvePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InMaskMSAA, const FSlateSceneDrawParams& InDrawParams);

/** Adds a pass that clears the erase mask and draws the area around the path into it */
void AddEraseMaskPass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InMaskTexture, TConstArrayView<FSlateEraseMaskPoint> InPath, const FSlateEraseMaskPlacement& InPlacement, const FEraserStyle& InStyle);

/** Adds the triangles of the geometry scene as lines (wireframe) into the given batched elements, each primitive placed by its transform */
void AddPrimitivesWireframe_RenderThread(FBatchedElements* InBatchedElements, const FGeometryScene& InGeometryScene, TConstArrayView<FTransform2f> InPrimitiveTransforms, const FSlateSceneDrawParams& InDrawParams);

/** Uploads the given chunks of a geometry scene into buffers for the GPU to draw from, one set of buffers per chunk. A chunk without triangles gets invalid buffers. */
TArray<FGeometryChunkBuffers> CreateGeometryChunkBuffers(FRHICommandListBase& InRHICmdList, TConstArrayView<const FGeometrySceneChunk*> InChunks);

/** Uploads the erase data of a geometry scene for the GPU to read. Returns invalid buffers when nothing is erased. */
FGeometryEraseBuffers CreateGeometryEraseBuffers(FRHICommandListBase& InRHICmdList, const FGeometrySceneErase& InGeometryErase);

/** Uploads the transforms placing each primitive of a geometry scene for the GPU to read. Returns an invalid view when there are none. */
FShaderResourceViewRHIRef CreatePrimitiveTransformsBuffer(FRHICommandListBase& InRHICmdList, TConstArrayView<FTransform2f> InPrimitiveTransforms);

/** Returns the range drawing every triangle of the scene. The array allocation is tied to the graph. */
TConstArrayView<FGeometryIndexRange> MakeSceneIndexRanges(FRDGBuilder& InGraphBuilder, const FGeometryScene& InGeometryScene);

/**
 * Returns the ranges drawing the triangles of the given primitives, in primitive order. Primitives next to each other in the scene share a range.
 * The array allocation is tied to the graph.
 * Invalid primitive indices and primitives without triangles are skipped, so the result can be empty.
 */
TConstArrayView<FGeometryIndexRange> MakePrimitiveIndexRanges(FRDGBuilder& InGraphBuilder, const FGeometryScene& InGeometryScene, TConstArrayView<int32> InPrimitiveIndices);

/** Adds a raster pass drawing the given geometry into the target, binding the given depth stencil if any. */
void AddGeometryPass_RenderThread(FRDGBuilder& InGraphBuilder
	, FRDGEventName&& InPassName
	, const FGeometryDraw& InDraw
	, FRDGTexture* InTargetTexture
	, FRDGTexture* InDepthStencilTexture
	, const FGeometryRenderState& InRenderState
	, const FSlateSceneDrawParams& InDrawParams
	, float InDisplayGamma);

} // UE::Doodle
