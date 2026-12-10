// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "RenderGraphFwd.h"
#include "Selection/DynamicMeshSelectables.h"
#include "Selection/DynamicMeshSelectionTriangleVisibilityPass.h"
#include "Selection/GeometrySelectionVisualizer.h"
#include "Selections/GeometrySelection.h"

class FSceneView;

namespace UE::Geometry
{

struct FDynamicMeshSelectableOverlayInputs
{
	FDynamicMeshSelectableBitMaskGPUPtr SelectionMask;
	FDynamicMeshSelectableBitMaskGPUPtr HoverMask;
	FDynamicMeshSelectableSoftWeightsGPUPtr SoftWeights;

	FTransform LocalToWorld = FTransform::Identity;
	FGeometrySelectionVisualizerStyle Style;

	FDynamicMeshSelectionVisibilityBuffer VisibilityBuffer;
	FDynamicMeshSelectionSurfaceDepth SurfaceDepth;

	FRDGTextureRef SceneDepth = nullptr;

	/**
	 * X-ray overlay for wireframe view modes, where the viewport shows the whole mesh: occluded elements are drawn
	 * dimmed instead of hidden, and lines and points are depth-sorted against each other through a shared depth target
	 * (see CreateDynamicMeshSelectableXRayDepth). Back-facing elements stay hidden so they still match what can be picked.
	 */
	bool bXRay = false;
};

enum class EDynamicMeshSelectableLineSelectionRule : uint8
{
	AnySelectable,
	AllSelectables
};

/** Push the user display settings to the render thread. InOccludedBrightness is clamped to [0, 1]. */
void SetDynamicMeshSelectableDisplaySettings(float InPointSizeUnscaledPixels, float InLineWidthUnscaledPixels, float InOccludedBrightness);
float GetDynamicMeshSelectableMaxPointSizePixels(const FDynamicMeshSelectionPixelSpace& InPixelSpace);
float GetDynamicMeshSelectableLineWidthPixels(const FDynamicMeshSelectionPixelSpace& InPixelSpace);

/** Cleared depth target that the line and point passes of one overlay layer share in x-ray mode. */
[[nodiscard]] FRDGTextureRef CreateDynamicMeshSelectableXRayDepth(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectableOverlayInputs& InOverlayInputs);

/**
 * @param InDrawnSelectableMask points the x-ray overlay draws, visible or occluded, required in x-ray mode
 * @param InOutXRayDepth shared x-ray depth target, required in x-ray mode and null otherwise
 */
void AddDynamicMeshSelectablePointOverlayPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	FRDGTextureRef InOutOverlayLayer,
	FRDGBufferRef InVertexPositionPerPoint,
	FRDGBufferRef InVisibleSelectableMask,
	FRDGBufferRef InDrawnSelectableMask = nullptr,
	FRDGTextureRef InOutXRayDepth = nullptr);

/** @param InOutXRayDepth shared x-ray depth target, required in x-ray mode and null otherwise */
void AddDynamicMeshSelectableLineOverlayPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	FRDGTextureRef InOutOverlayLayer,
	FRDGBufferRef InVertexPositionPairPerLine,
	FRDGBufferRef InVertexIDPairPerLine,
	bool bInSelectableIndexIsLineIndex,
	FRDGBufferRef InSelectablesPerLine,
	uint32 InNumSelectablesPerLine,
	EDynamicMeshSelectableLineSelectionRule InSelectionRule,
	FRDGTextureRef InOutXRayDepth = nullptr);

void AddDynamicMeshSelectableTriangleOverlayPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	FRDGTextureRef InOutOverlayLayer,
	FRDGBufferRef InVertexPositionsPerTriangleCorner,
	bool bInSelectableFaceIndexIsTriangleIndex,
	FRDGBufferRef InSelectableFacePerTriangle);

FDynamicMeshSelectableBitMaskGPURef AddDynamicMeshSelectableApplyMarqueePreviewPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableBitMaskGPU& InSelectionMask,
	const FDynamicMeshSelectableBitMaskGPU& InSelectableInRegionMask,
	EGeometrySelectionChangeType InChangeType);

}
