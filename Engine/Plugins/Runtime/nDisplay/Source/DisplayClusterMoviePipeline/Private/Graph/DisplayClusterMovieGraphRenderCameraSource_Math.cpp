// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/DisplayClusterMovieGraphRenderCameraSource.h"

#include "Math/DisplayClusterProjectionMath.h"
#include "Render/Viewport/IDisplayClusterViewport.h"

#include "Graph/MovieGraphDefaultRenderer.h"

// Validates the round-trip encoding of the nDisplay projection matrix through FMinimalViewInfo
// (FOV, AspectRatio, OffCenterProjectionOffset). Certain MRP node configurations can modify
// ViewInfo and silently break the encoding. Temporary: remove once the encoding is stable.
#define DISPLAYCLUSTERMOVIEGRAPH_VALIDATE_PROJECTION_ENCODING 1

void FDisplayClusterMovieGraphRenderCameraSource::SetupCameraViewProjectionData(const int32 InCameraIndex, FSceneViewProjectionData& InOutProjectionData) const
{
	int32 ContextNum = 0;
	IDisplayClusterViewport* Viewport = FindViewport(InCameraIndex, ContextNum);
	if (!Viewport || !Viewport->GetContexts().IsValidIndex(ContextNum))
	{
		return;
	}

	const FDisplayClusterViewport_Context& SrcContext = Viewport->GetContexts()[ContextNum];

	// When tiling, MRG renders into a tile-sized backbuffer and rewrites the aspect ratio and off-center parameters,
	// so the round-trip check does not apply and the view rect must stay the backbuffer rect.
	// ModifyProjectionMatrixForTiling() rebuilds the projection from the nDisplay frustum.
	if (!RenderSettings->IsTilingEnabled())
	{
		// Temporary validation: encoding the nDisplay projection matrix into FMinimalViewInfo parameters
		// (FOV, AspectRatio, OffCenterProjectionOffset) and recovering it via CalculateProjectionMatrix()
		// is a new feature. This check verifies the round-trip math is correct and should be removed
		// once the encoding is well-tested.
#if DISPLAYCLUSTERMOVIEGRAPH_VALIDATE_PROJECTION_ENCODING
		if (!FDisplayClusterProjectionMath::MatricesNearlyEqual(
			InOutProjectionData.ProjectionMatrix, SrcContext.GetRenderProjectionMatrix())
			&& CameraViewports.IsValidIndex(InCameraIndex))
		{
			UE_LOGF(LogMovieRenderPipeline, Warning,
				"nDisplay projection matrix encoding mismatch for viewport '%ls'.\n  Computed: %ls\n  Expected: %ls",
				*CameraViewports[InCameraIndex].GetUniqueCameraName(),
				*InOutProjectionData.ProjectionMatrix.ToString(),
				*SrcContext.GetRenderProjectionMatrix().ToString()
			);
		}
#endif /** DISPLAYCLUSTERMOVIEGRAPH_VALIDATE_PROJECTION_ENCODING */

		// nDisplay camera aspect ratio should ignore RTT aspect ratio.
		InOutProjectionData.SetViewRectangle(SrcContext.RenderTargetRect);
	}

	// Set the view origin to the eye location for this context (stereo offset already applied).
	InOutProjectionData.ViewOrigin = SrcContext.ViewData.RenderLocation;
}

bool FDisplayClusterMovieGraphRenderCameraSource::GetCameraOverscannedResolution(const int32 InCameraIndex, FIntPoint& InOutResolution, FIntRect& InOutCropRect, float& InOutOverscanFraction) const
{
	int32 ContextNum = 0;
	IDisplayClusterViewport* Viewport = FindViewport(InCameraIndex, ContextNum);
	if (!Viewport || !Viewport->GetContexts().IsValidIndex(ContextNum))
	{
		return false;
	}

	const FDisplayClusterViewport_Context& SrcContext = Viewport->GetContexts()[ContextNum];
	InOutResolution = SrcContext.RenderTargetRect.Size();
	InOutCropRect   = SrcContext.OverscanInnerRenderTargetRect;

	// Disable overscan for MRP because nDisplay already handles it.
	InOutOverscanFraction = 0.f;

	return true;
}


bool FDisplayClusterMovieGraphRenderCameraSource::ModifyProjectionMatrixForTiling(
		const int32 InCameraIndex,
		const UE::MovieGraph::DefaultRenderer::FMovieGraphTilingParams& InTilingParams,
		const bool bInOrthographic,
		FMatrix& InOutProjectionMatrix,
		float& OutDoFSensorScale) const
{
	// Without tiling the MRG implementation is a no-op.
	if (InTilingParams.TileCount.X <= 1 && InTilingParams.TileCount.Y <= 1)
	{
		return false;
	}

	int32 ContextNum = 0;
	IDisplayClusterViewport* Viewport = FindViewport(InCameraIndex, ContextNum);
	if (!Viewport || !Viewport->GetContexts().IsValidIndex(ContextNum))
	{
		return false;
	}

	const FDisplayClusterViewport_Context& SrcContext = Viewport->GetContexts()[ContextNum];

	// Full viewport size in pixels; this is the MRG accumulator resolution (see GetCameraOverscannedResolution()).
	const FVector2D FullSize(SrcContext.RenderTargetRect.Size());
	if (FullSize.X <= 0 || FullSize.Y <= 0)
	{
		return false;
	}

	// Asymmetric near-plane extents (X=Left, Y=Right, Z=Top, W=Bottom) that nDisplay built the render
	// projection matrix from; the overscan extents are selected when overscan is used.
	const FDisplayClusterViewport_Context::FCachedProjectionData& ProjectionData = SrcContext.ProjectionData;
	if (!ProjectionData.bValid)
	{
		return false;
	}

	const FVector4& Extents = SrcContext.GetRenderNearPlaneExtents();
	const double Left   = Extents.X;
	const double Right  = Extents.Y;
	const double Top    = Extents.Z;
	const double Bottom = Extents.W;

	// Tile rect in accumulator pixels, including the overlap on each side.
	// Same layout as FMovieGraphDeferredPass::Render(): OverlappedOffset = TileIndex * TileSize - Pad, extent TileSize + 2 * Pad.
	// Normalizing by the full viewport size (not TileSize * TileCount) keeps the frustum edge on the accumulator edge
	// when the viewport size is not divisible by the tile count.
	const FVector2D TileSize(InTilingParams.TileSize);
	const FVector2D OverlapPad(InTilingParams.OverlapPad);
	const FVector2D TileMin = FVector2D(InTilingParams.TileIndexes) * TileSize - OverlapPad;
	const FVector2D TileMax = TileMin + TileSize + OverlapPad * 2.;

	// Pixel Y grows down, from Top to Bottom.
	const FVector2D TileUVMin = TileMin / FullSize;
	const FVector2D TileUVMax = TileMax / FullSize;

	// Tile sub-frustum: the near-plane position is linear in screen space.
	const double TileLeft   = Left + (Right - Left) * TileUVMin.X;
	const double TileRight  = Left + (Right - Left) * TileUVMax.X;
	const double TileTop    = Top  - (Top - Bottom) * TileUVMin.Y;
	const double TileBottom = Top  - (Top - Bottom) * TileUVMax.Y;

	InOutProjectionMatrix = FDisplayClusterProjectionMath::MakeAsymmetricProjectionMatrix(
		FVector4(TileLeft, TileRight, TileTop, TileBottom),
		FVector2D(ProjectionData.ZNear, ProjectionData.ZFar));

	// Tile width as a fraction of the full frustum, overlap included.
	OutDoFSensorScale = static_cast<float>(TileUVMax.X - TileUVMin.X);

	return true;
}
