// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tokens/IDisplayClusterMoviePipelineToken.h"

namespace UE::DisplayClusterMoviePipeline
{
	// A child token shares the metadata group of its parent and writes only its own key:
	// the node window is written by FNodeToken alone.

	/**
	 * {ndisplay_node}: cluster node ID. Metadata "ndisplay/node/name".
	 * Also writes the node application window: "ndisplay/node/window/x|y|width|height".
	 */
	class FNodeToken : public IToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_node"); }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/node"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("name"); }
		virtual bool IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const override;
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override;
		//~ End IToken
	};

	/** {ndisplay_node_host}: cluster node host address. Metadata "ndisplay/node/host". */
	class FNodeHostToken final : public FNodeToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_node_host"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("host"); }
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;

		// Own key only: the node window is written by FNodeToken.
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override
		{
			IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);
		}
		//~ End IToken
	};
} //~ namespace UE::DisplayClusterMoviePipeline
