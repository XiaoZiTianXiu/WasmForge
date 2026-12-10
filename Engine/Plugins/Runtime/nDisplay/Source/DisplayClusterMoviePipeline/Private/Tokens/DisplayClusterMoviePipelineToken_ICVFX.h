// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tokens/DisplayClusterMoviePipelineToken_Viewport.h"

namespace UE::DisplayClusterMoviePipeline
{
	/**
	 * {ndisplay_viewport_icvfx}: ICVFX role suffix ("ChromakeyCard", "LightCardUnder", "LightCardOver", or "LightCard" with short ICVFX names).
	 * UV light cards use the same names with a "UV" prefix (reserved). Empty for other viewports.
	 * Metadata "ndisplay/viewport/icvfx".
	 */
	class FViewportICVFXToken final : public FViewportToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_viewport_icvfx"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("icvfx"); }
		virtual bool IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const override;
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;

		// Own key only: the viewport data is written by FViewportToken.
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override
		{
			IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);
		}
		//~ End IToken
	};

	/**
	 * Metadata only: the ICVFX camera that drives an inner frustum viewport. Not a filename token.
	 * Writes under "ndisplay/viewport/icvfx_camera/": render_order, chromakey_color, external_actor, world/pos|rot and stage/pos|rot.
	 * Written for inner frustum viewports only.
	 */
	class FViewportICVFXCameraToken final : public IToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_viewport_icvfx_camera"); }
		virtual bool IsFilenameToken() const override { return false; }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/viewport/icvfx_camera"); }
		virtual bool IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const override;
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override;
		//~ End IToken
	};
} //~ namespace UE::DisplayClusterMoviePipeline
