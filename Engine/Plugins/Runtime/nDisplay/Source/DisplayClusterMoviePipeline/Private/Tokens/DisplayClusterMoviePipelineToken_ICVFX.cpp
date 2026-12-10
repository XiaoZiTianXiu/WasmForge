// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tokens/DisplayClusterMoviePipelineToken_ICVFX.h"
#include "Tokens/DisplayClusterMoviePipelineMetadataUtils.h"

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"

#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes_ICVFX.h"
#include "DisplayClusterRootActor.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"

#include "CineCameraActor.h"
#include "CineCameraComponent.h"

namespace UE::DisplayClusterMoviePipeline
{
	//////////////////////////////////////////////////////////////////////////
	// Viewport ICVFX

	bool FViewportICVFXToken::IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const
	{
		return EnumHasAnyFlags(InCameraInfo.ViewportFlags,
			  EDisplayClusterViewportFlags::ICVFX_ChromaKey
			| EDisplayClusterViewportFlags::ICVFX_LightCard
			| EDisplayClusterViewportFlags::ICVFX_UVLightCard);
	}

	FString FViewportICVFXToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		const EDisplayClusterViewportFlags ViewportFlags = InCameraInfo.ViewportFlags;
		const bool bOverInnerFrustum = EnumHasAllFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_Modifier_RenderOverInnerFrustum);

		if (EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_ChromaKey))
		{
			return InCameraInfo.ClusterInfo->GetChromakeyCardFilenameSuffix();
		}
		else if (EnumHasAllFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_LightCard))
		{
			return InCameraInfo.ClusterInfo->GetLightCardFilenameSuffix(bOverInnerFrustum);
		}
		else if (EnumHasAllFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_UVLightCard))
		{
			// UV Light Cards Not implemented for MRG. Reserved.
			return InCameraInfo.ClusterInfo->GetUVLightCardFilenameSuffix(bOverInnerFrustum);
		}

		return TEXT("");
	}

	//////////////////////////////////////////////////////////////////////////
	// Viewport ICVFX Camera

	bool FViewportICVFXCameraToken::IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const
	{
		return EnumHasAnyFlags(InCameraInfo.ViewportFlags, EDisplayClusterViewportFlags::ICVFX_InnerFrustum);
	}

	void FViewportICVFXCameraToken::GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport,
		TMap<FString, FString>& InOutMetadata) const
	{
		IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);

		// The stage space transform needs the context of this camera.
		const FDisplayClusterViewport_Context* Context = FindContext(InCameraInfo, InViewport);
		if (!Context)
		{
			return;
		}
		const FDisplayClusterViewport_Context& SrcContext = *Context;

		// nullptr disables the metadata of this token.
		const TCHAR* ICVFXCameraMetadataKeyPath = FViewportICVFXCameraToken::GetMetadataKeyPath();
		if (!ICVFXCameraMetadataKeyPath)
		{
			return;
		}

		const FString ICVFXCameraMetadataPrefix = MakeMetadataKey(InMetadataPrefix, ICVFXCameraMetadataKeyPath);

		// Inner frustum viewports use the ICVFX camera component name as base id.
		const ADisplayClusterRootActor* RootActor = InViewport.GetConfiguration().GetRootActor(EDisplayClusterRootActorType::Scene);
		const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent = RootActor
			? RootActor->GetComponentByName<UDisplayClusterICVFXCameraComponent>(InCameraInfo.ViewportBaseId)
			: nullptr;

		if (!ICVFXCameraComponent)
		{
			return;
		}

		const FDisplayClusterConfigurationICVFX_CameraSettings& CameraSettings = ICVFXCameraComponent->GetCameraSettingsICVFX();

		InOutMetadata.Add(ICVFXCameraMetadataPrefix + TEXT("/render_order"), FString::FromInt(CameraSettings.RenderSettings.RenderOrder));

		if (const FDisplayClusterConfigurationICVFX_StageSettings* StageSettings = InViewport.GetConfiguration().GetStageSettings())
		{
			InOutMetadata.Add(ICVFXCameraMetadataPrefix + TEXT("/chromakey_color"), CameraSettings.Chromakey.GetChromakeyColor(*StageSettings).ToString());
		}

		// ICVFX camera that drives this inner frustum.
		{
			// Identity. The external actor is only written when a Cine Camera Actor overrides the component.
			if (const ACineCameraActor* ExternalCameraActor = CameraSettings.GetExternalCineCameraActor())
			{
				InOutMetadata.Add(ICVFXCameraMetadataPrefix + TEXT("/external_actor"), ExternalCameraActor->GetName());
			}

			// Tracked camera transform, before stereo offset and inner frustum rotation/offset (unlike view_data).
			// Mirrors GetActualCineCameraComponent(), which is non-const: external cine camera if set, else the ICVFX component.
			const UCineCameraComponent* ExternalCineCameraComponent = CameraSettings.GetExternalCineCameraComponent();
			const USceneComponent* ActualCameraComponent = ExternalCineCameraComponent ? ExternalCineCameraComponent : ICVFXCameraComponent;

			const FTransform CameraToWorld = ActualCameraComponent->GetComponentTransform();
			AddVectorMetadata(InOutMetadata, ICVFXCameraMetadataPrefix + TEXT("/world/pos"), CameraToWorld.GetLocation());
			AddRotatorMetadata(InOutMetadata, ICVFXCameraMetadataPrefix + TEXT("/world/rot"), CameraToWorld.Rotator());

			// Stage space, relative to the same root actor transform written to ndisplay/actor/pos|rot.
			const FTransform CameraToStage = CameraToWorld.GetRelativeTransform(SrcContext.RootActorToWorld);
			AddVectorMetadata(InOutMetadata, ICVFXCameraMetadataPrefix + TEXT("/stage/pos"), CameraToStage.GetLocation());
			AddRotatorMetadata(InOutMetadata, ICVFXCameraMetadataPrefix + TEXT("/stage/rot"), CameraToStage.Rotator());
		}
	}
} //~ namespace UE::DisplayClusterMoviePipeline
