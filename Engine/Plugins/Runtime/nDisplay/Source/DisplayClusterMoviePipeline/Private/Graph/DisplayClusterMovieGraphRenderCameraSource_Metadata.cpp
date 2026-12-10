// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/DisplayClusterMovieGraphRenderCameraSource.h"

#include "Components/DisplayClusterCameraComponent.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Render/Projection/IDisplayClusterProjectionPolicy.h"
#include "Render/Viewport/IDisplayClusterViewport.h"

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"
#include "Tokens/DisplayClusterMoviePipelineTokenRegistry.h"

#include "Graph/MovieGraphDefaultRenderer.h"
#include "MoviePipelineUtils.h"

namespace UE::DisplayClusterMovieGraph
{
	/**
	 * Emits CineCamera metadata (focal length, aperture, focus distance, etc.) when the active camera of the viewport is a CineCameraComponent.
	 * Resolution order: DCRA ViewPoint component's target camera, then projection policy camera override (e.g. 'camera' policy type).
	 *
	 * @param InViewport        nDisplay Viewport.
	 * @param InMetadataPrefix  Metadata prefix of the render pass (see UE::MoviePipeline::GetMetadataPrefixPath()).
	 * @param InOutMetadata     Map to receive the additional key/value metadata pairs.
	 */
	static void AddCineCameraMetadata(
		const IDisplayClusterViewport& InViewport,
		const FString& InMetadataPrefix,
		TMap<FString, FString>& InOutMetadata)
	{
		UCameraComponent* CameraComponent = nullptr;

		// Start with the camera resolved from the DCRA ViewPoint component.
		if (UDisplayClusterCameraComponent* ViewPointComponent = InViewport.GetViewPointCameraComponent(EDisplayClusterRootActorType::Scene))
		{
			CameraComponent = ViewPointComponent->GetTargetCameraComponent(InViewport.GetConfiguration());
		}

		// Projection policy may supply its own camera (e.g. 'camera' policy), which takes priority.
		if (InViewport.GetProjectionPolicy().IsValid())
		{
			if (UCameraComponent* CustomCameraComponent = InViewport.GetProjectionPolicy()->GetCameraComponent())
			{
				CameraComponent = CustomCameraComponent;
			}
		}

		// Only CineCameraComponents carry the extra cinematic properties we want to record.
		if (UCineCameraComponent* CineCameraComponent = Cast<UCineCameraComponent>(CameraComponent))
		{
			// ICVFX camera component can reference external CineCamera.
			if (UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent = Cast<UDisplayClusterICVFXCameraComponent>(CineCameraComponent))
			{
				CineCameraComponent = ICVFXCameraComponent->GetActualCineCameraComponent();
			}

			UE::MoviePipeline::GetMetadataFromCineCamera(CineCameraComponent, InMetadataPrefix, InOutMetadata);
		}
	}
} // namespace UE::DisplayClusterMovieGraph

//////////////////////////////////////////////////////////////////////////
// FDisplayClusterMovieGraphRenderCameraSource

void FDisplayClusterMovieGraphRenderCameraSource::ApplyCameraOverridesToSampleState(
	const int32 InCameraIndex,
	const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier,
	UE::MovieGraph::FMovieGraphSampleState& InOutSampleState) const
{
	if (!CameraViewports.IsValidIndex(InCameraIndex))
	{
		return;
	}

	const UE::DisplayClusterMoviePipeline::FViewportCameraInfo& CameraInfo = CameraViewports[InCameraIndex];

	// Override {camera_name} token.
	// Never empty: {ndisplay_viewport} is always enabled, which keeps nDisplay viewports on the multi-camera code paths.
	{
		InOutSampleState.CameraNameTokenOverrides.Empty();
		for (const TSharedRef<const UE::DisplayClusterMoviePipeline::IToken>& CameraNameToken : UE::DisplayClusterMoviePipeline::FTokenRegistry::Get().GetCameraNameTokens())
		{
			// Only filename tokens can be resolved: any other {token} would stay as a literal in the path.
			if (!CameraNameToken->IsFilenameToken() || !CameraNameToken->IsTokenEnabled(CameraInfo))
			{
				continue;
			}

			// Same tokens as UniqueCameraName: skip the ones with an empty value.
			InOutSampleState.CameraNameTokenOverrides.Add(FString::Printf(TEXT("{%s}"), CameraNameToken->GetTokenName()));
		}
	}

	// Set additional format args
	for (const TSharedRef<const UE::DisplayClusterMoviePipeline::IToken>& Token : UE::DisplayClusterMoviePipeline::FTokenRegistry::Get().GetTokens())
	{
		if (!Token->IsFilenameToken() || !Token->IsTokenEnabled(CameraInfo))
		{
			continue;
		}

		InOutSampleState.AdditionalFormatArgs.Add(Token->GetTokenName(), Token->GetTokenValue(CameraInfo));
	}

	// Generate layer name for all viewports. Special token '@autolayer' used to force layer name generation.
	// Since this leaves no unnamed pass, the unnamed "primary" RGBA layer is instead injected by the
	// CVar "MoviePipeline.ForcePrimaryRGBALayer" (see MovieGraphImageSequenceOutputNode.cpp).
	InOutSampleState.LayerNameOverride = TEXT("@autolayer");

	// Get viewport metadata.
	if (const IDisplayClusterViewport* Viewport = FindViewport(CameraInfo))
	{
		const FString MetadataPrefix = UE::MoviePipeline::GetMetadataPrefixPath(InRenderDataIdentifier);

		for (const TSharedRef<const UE::DisplayClusterMoviePipeline::IToken>& Token : UE::DisplayClusterMoviePipeline::FTokenRegistry::Get().GetTokens())
		{
			if (!Token->IsTokenEnabled(CameraInfo))
			{
				continue;
			}

			Token->GetFileMetadata(CameraInfo, MetadataPrefix, *Viewport, InOutSampleState.AdditionalFileMetadata);
		}

		UE::DisplayClusterMovieGraph::AddCineCameraMetadata(*Viewport, MetadataPrefix, InOutSampleState.AdditionalFileMetadata);
	}
}

void FDisplayClusterMovieGraphRenderCameraSource::GetFormatResolveArgs(const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier, FMovieGraphResolveArgs& OutMergedFormatArgs)
{
	// Static function called by the editor UI to enumerate available filename tokens.
	// No DCRA or live viewports are present in that context: tokens only, every token with an empty value.
	for (const TSharedRef<const UE::DisplayClusterMoviePipeline::IToken>& Token : UE::DisplayClusterMoviePipeline::FTokenRegistry::Get().GetTokens())
	{
		if (Token->IsFilenameToken())
		{
			// A set of Key/Value pairs for output filename format strings (without {}) and their values.
			OutMergedFormatArgs.FilenameArguments.Add(Token->GetTokenName(), FString());
		}
	}
}
