// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tokens/DisplayClusterMoviePipelineToken_Viewport.h"
#include "Tokens/DisplayClusterMoviePipelineMetadataUtils.h"

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"

#include "Render/Projection/IDisplayClusterProjectionPolicy.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"

namespace UE::DisplayClusterMoviePipeline
{
	//////////////////////////////////////////////////////////////////////////
	// Viewport

	FString FViewportToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		if (EnumHasAllFlags(InCameraInfo.ViewportFlags, EDisplayClusterViewportFlags::ICVFX_UVLightCard))
		{
			// reserved.
			return TEXT("UVLightCard");
		}

		return InCameraInfo.ViewportBaseId;
	}

	void FViewportToken::GetFileMetadata(
		const FViewportCameraInfo& InCameraInfo,
		const FString& InMetadataPrefix,
		const IDisplayClusterViewport& InViewport,
		TMap<FString, FString>& InOutMetadata) const
	{
		IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);

		// nullptr disables the metadata of this token, including the viewport data.
		const TCHAR* ViewportMetadataKeyPath = FViewportToken::GetMetadataKeyPath();
		if (!ViewportMetadataKeyPath)
		{
			return;
		}

		const FString ViewportMetadataPrefix = MakeMetadataKey(InMetadataPrefix, ViewportMetadataKeyPath);

		// 5.8 compatibility: old "ndisplay/viewport" key, holds the unique viewport ID. Remove after 5.9.
		InOutMetadata.Add(ViewportMetadataPrefix, InCameraInfo.ViewportId);

		// Viewport region on the node backbuffer, as in the nDisplay config (before output remap).
		// ICVFX viewports are composed by shaders and are not on the backbuffer, so they have no region.
		if (InViewport.GetRenderSettings().bVisible)
		{
			AddRectMetadata(InOutMetadata, ViewportMetadataPrefix + TEXT("/region"), InViewport.GetRenderSettings().Rect);
		}

		// Projection policy and its config parameters.
		if (const TSharedPtr<IDisplayClusterProjectionPolicy, ESPMode::ThreadSafe>& ProjectionPolicy = InViewport.GetProjectionPolicy())
		{
			const FString ProjectionMetadataPrefix = ViewportMetadataPrefix + TEXT("/projection_policy");

			InOutMetadata.Add(ProjectionMetadataPrefix + TEXT("/type"), ProjectionPolicy->GetType());
			for (const TPair<FString, FString>& Parameter : ProjectionPolicy->GetParameters())
			{
				InOutMetadata.Add(FString::Printf(TEXT("%s/parameters/%s"), *ProjectionMetadataPrefix, *Parameter.Key), Parameter.Value);
			}
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// FViewportViewDataToken

	// nDisplay viewport ViewProjection data
	void FViewportViewDataToken::GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport,
		TMap<FString, FString>& InOutMetadata) const
	{
		IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);

		// The view data describes the rendered view, so it needs the context of this camera.
		const FDisplayClusterViewport_Context* Context = FindContext(InCameraInfo, InViewport);
		if (!Context)
		{
			return;
		}
		const FDisplayClusterViewport_Context& SrcContext = *Context;

		// nullptr disables the metadata of this token.
		const TCHAR* ViewDataMetadataKeyPath = FViewportViewDataToken::GetMetadataKeyPath();
		if (!ViewDataMetadataKeyPath)
		{
			return;
		}

		const FString ViewDataMetadataPrefix = MakeMetadataKey(InMetadataPrefix, ViewDataMetadataKeyPath);

		// Render eye position: the actual view origin passed to the scene renderer.
		// In stereo contexts it is offset from the camera head (pivot) by the eye offset.
		AddVectorMetadata(InOutMetadata, ViewDataMetadataPrefix + TEXT("/pos"), SrcContext.ViewData.RenderLocation);
		AddRotatorMetadata(InOutMetadata, ViewDataMetadataPrefix + TEXT("/rot"), SrcContext.ViewData.RenderRotation);

		// For stereo viewports, also record the camera head (pivot) position shared by both eyes.
		// Omitted for mono, where it equals view_data/pos.
		if (InCameraInfo.bStereoRendering)
		{
			AddVectorMetadata(InOutMetadata, ViewDataMetadataPrefix + TEXT("/origin"), SrcContext.ViewData.RenderCameraLocation);

			// 5.8 compatibility: old "originPos" key. It holds the eye position (same value as view_data/pos, not view_data/origin).
			// Remove after 5.9.
			AddVectorMetadata(InOutMetadata, InMetadataPrefix + TEXT("/originPos"), SrcContext.ViewData.RenderLocation);
		}

		// nDisplay projection matrices and clipping planes.
		if (SrcContext.ProjectionData.bValid)
		{
			// Frustum without overscan.
			InOutMetadata.Add(ViewDataMetadataPrefix + TEXT("/projection/matrix"), SrcContext.ProjectionMatrix.ToString());

			// Frustum actually rendered when overscan is used.
			if (SrcContext.ProjectionData.bUseOverscan)
			{
				InOutMetadata.Add(ViewDataMetadataPrefix + TEXT("/projection/overscan_matrix"), SrcContext.OverscanProjectionMatrix.ToString());
			}

			InOutMetadata.Add(ViewDataMetadataPrefix + TEXT("/projection/z_near"), FString::SanitizeFloat(SrcContext.ProjectionData.ZNear));
			InOutMetadata.Add(ViewDataMetadataPrefix + TEXT("/projection/z_far"), FString::SanitizeFloat(SrcContext.ProjectionData.ZFar));
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// Viewport Eye

	bool FViewportEyeToken::IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const
	{
		return InCameraInfo.bStereoRendering;
	}

	FString FViewportEyeToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		if (InCameraInfo.bStereoRendering)
		{
			// Stereo: context 0 is the left eye, context 1 the right eye.
			return !InCameraInfo.ContextNum ? TEXT("left") : TEXT("right");
		}

		return TEXT("");
	}
} //~ namespace UE::DisplayClusterMoviePipeline
