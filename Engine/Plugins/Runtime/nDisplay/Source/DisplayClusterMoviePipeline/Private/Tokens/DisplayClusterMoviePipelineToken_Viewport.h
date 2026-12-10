// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tokens/IDisplayClusterMoviePipelineToken.h"

namespace UE::DisplayClusterMoviePipeline
{
	// A child token shares the metadata group of its parent and writes only its own key:
	// the viewport data is written by FViewportToken alone.

	/**
	 * {ndisplay_viewport}: viewport name. ICVFX camera name for inner frustum and chromakey viewports.
	 * Metadata "ndisplay/viewport/name".
	 * Also writes the viewport data under "ndisplay/viewport/": region (backbuffer viewports only) and projection policy.
	 * The rendered view and the ICVFX camera are written by FViewportViewDataToken and FViewportICVFXCameraToken.
	 */
	class FViewportToken : public IToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_viewport"); }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/viewport"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("name"); }
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override;
		//~ End IToken
	};

	/**
	 * Metadata only: the rendered view of the camera. Not a filename token.
	 * Writes under "ndisplay/viewport/view_data/": pos|rot, origin (stereo only) and projection/matrix|overscan_matrix|z_near|z_far.
	 * Also writes the 5.8 compatibility key "originPos" at the metadata prefix root.
	 */
	class FViewportViewDataToken final : public IToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_viewport_view_data"); }
		virtual bool IsFilenameToken() const override { return false; }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/viewport/view_data"); }
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override;
		//~ End IToken
	};

	/** {ndisplay_viewport_eye}: stereo eye ("left" or "right"). Empty for mono. Metadata "ndisplay/viewport/eye". */
	class FViewportEyeToken final : public FViewportToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_viewport_eye"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("eye"); }
		virtual bool IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const override;
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;

		// Own key only: the viewport data is written by FViewportToken.
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override
		{
			IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);
		}
		//~ End IToken
	};

} //~ namespace UE::DisplayClusterMoviePipeline
