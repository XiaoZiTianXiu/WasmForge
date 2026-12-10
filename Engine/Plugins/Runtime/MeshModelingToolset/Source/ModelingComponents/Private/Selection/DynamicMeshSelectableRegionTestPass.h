// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Math/IntRect.h"
#include "Math/Vector2D.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "Misc/Optional.h"
#include "RenderGraphFwd.h"
#include "Selection/DynamicMeshSelectables.h"
#include "Selection/DynamicMeshSelectionTriangleVisibilityPass.h"

namespace UE::Geometry
{

struct FDynamicMeshSelectableRegionTestInputs
{
	int32 NumSelectables = 0;

	FIntRect RegionBounds;
	FRDGTextureRef RegionMask = nullptr;

	bool bIncludeOccluded = false;
};

struct FDynamicMeshSelectableCollectInRegionOperation
{
	FRDGBufferRef OutSelectableInRegionMask = nullptr;
};

struct FDynamicMeshSelectablePickOperation
{
	FVector2f CursorPosition = FVector2f::ZeroVector;
	float TolerancePixels = 0.0f;

	TOptional<uint32> CycleStartSelectableIndex;

	EDynamicMeshSelectablePickStage Stage = EDynamicMeshSelectablePickStage::FindMinDistance;
	FRDGBufferRef PreferredSelectableMask = nullptr;
	FRDGBufferRef InOutNearestSelectable = nullptr;
};

FRDGTextureRef AddDynamicMeshSelectionRegionMaskPass(
	FRDGBuilder& InOutGraphBuilder, const FIntRect& InRegionBounds, TConstArrayView<FVector2f> InViewPixelPolygon);

void AddDynamicMeshSelectableVertexRegionTestPass(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectableRegionTestInputs& InRegionTestInputs,
	const FDynamicMeshSelectableRegionTestOperation& InOperation,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer);

void AddDynamicMeshSelectableEdgeRegionTestPass(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectableRegionTestInputs& InRegionTestInputs,
	const FDynamicMeshSelectableRegionTestOperation& InOperation,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer,
	bool bInSelectableIndexIsLineIndex,
	FRDGBufferRef InSelectableEdgePerLine);

void AddDynamicMeshSelectableFaceRegionTestPass(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectableRegionTestInputs& InRegionTestInputs,
	const FDynamicMeshSelectableRegionTestOperation& InOperation,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer,
	bool bInSelectableFaceIndexIsTriangleIndex,
	FRDGBufferRef InSelectableFacePerTriangle);

}
