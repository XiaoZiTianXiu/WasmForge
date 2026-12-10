// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "RenderGraphFwd.h"
#include "Selection/DynamicMeshSelectionPixelSpace.h"

namespace UE::Geometry
{

struct FDynamicMeshSelectionTriangleVisibilityInputs
{
	FMatrix LocalToWorld = FMatrix::Identity;
	FMatrix44f LocalToClip = FMatrix44f::Identity;

	FVector3f LocalViewOrigin = FVector3f::ZeroVector;
	FVector3f LocalViewDirection = FVector3f::ForwardVector;
	bool bPerspective = true;
	bool bShowBackFaces = true;

	FDynamicMeshSelectionPixelSpace PixelSpace;
};

struct FDynamicMeshSelectionSurfaceDepth
{
	FRDGTextureRef Depth = nullptr;
	FRDGTextureRef DepthGradient = nullptr;

	bool IsValid() const
	{
		return Depth != nullptr && DepthGradient != nullptr;
	}
};

struct FDynamicMeshSelectionVisibilityBuffer
{
	FRDGTextureRef TriangleIndex = nullptr;
	FRDGBufferRef VertexPositionsPerTriangleCorner = nullptr;
	FRDGBufferRef VertexPositionPerPoint = nullptr;
	FRDGBufferRef VertexPositionPairPerLine = nullptr;

	FRDGBufferRef FrontFacingPointMask = nullptr;
	FRDGBufferRef FrontFacingLineMask = nullptr;
	FRDGBufferRef FrontFacingFaceMask = nullptr;

	FMatrix LocalToWorld = FMatrix::Identity;
	FMatrix44f LocalToClip = FMatrix44f::Identity;

	FVector3f LocalViewOrigin = FVector3f::ZeroVector;
	FVector3f LocalViewDirection = FVector3f::ForwardVector;
	bool bPerspective = true;
	bool bShowBackFaces = true;

	FDynamicMeshSelectionPixelSpace PixelSpace;

	bool IsValid() const
	{
		return TriangleIndex != nullptr && VertexPositionsPerTriangleCorner != nullptr && PixelSpace.IsValid();
	}
};

float GetDynamicMeshSelectionFrontFaceSign(const FMatrix& InLocalToWorld);

FDynamicMeshSelectionVisibilityBuffer AddDynamicMeshSelectionTriangleVisibilityPass(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectionTriangleVisibilityInputs& InVisibilityInputs, FRDGBufferRef InVertexPositionsPerTriangleCorner,
	FDynamicMeshSelectionSurfaceDepth& OutSurfaceDepth);

FDynamicMeshSelectableOcclusionParameters GetDynamicMeshSelectableOcclusionParameters(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer);

FRDGBufferRef AddDynamicMeshSelectableFrontFacingPass(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer,
	FRDGBufferRef InElementPerTriangleSlot,
	uint32 InNumSlotsPerTriangle,
	uint32 InNumElements,
	const TCHAR* InName);

}
