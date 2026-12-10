// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tokens/DisplayClusterMoviePipelineToken_Node.h"
#include "Tokens/DisplayClusterMoviePipelineMetadataUtils.h"

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"

namespace UE::DisplayClusterMoviePipeline
{
	//////////////////////////////////////////////////////////////////////////
	// Node

	bool FNodeToken::IsTokenEnabled(const FViewportCameraInfo& InCameraInfo) const
	{
		// The logic from cluster info can disable node token.
		if (!InCameraInfo.ClusterInfo->IsNodeTokenEnabled())
		{
			return false;
		}

		// Exclude InnerFrustum, ChromakeyCard and UVLightCard viewports: they are rendered once for the whole cluster.
		return !EnumHasAnyFlags(InCameraInfo.ViewportFlags,
			  EDisplayClusterViewportFlags::ICVFX_InnerFrustum
			| EDisplayClusterViewportFlags::ICVFX_ChromaKey
			| EDisplayClusterViewportFlags::ICVFX_UVLightCard);
	}

	FString FNodeToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		return InCameraInfo.ClusterNodeInfo->Id;
	}

	void FNodeToken::GetFileMetadata(
		const FViewportCameraInfo& InCameraInfo,
		const FString& InMetadataPrefix,
		const IDisplayClusterViewport& InViewport,
		TMap<FString, FString>& InOutMetadata) const
	{
		IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);

		// nullptr disables the metadata of this token, including the node window.
		const TCHAR* NodeMetadataKeyPath = FNodeToken::GetMetadataKeyPath();
		if (!NodeMetadataKeyPath)
		{
			return;
		}

		const FString NodeMetadataPrefix = MakeMetadataKey(InMetadataPrefix, NodeMetadataKeyPath);

		// Node application window on its host desktop (host-local coordinates, as in the nDisplay config).
		AddRectMetadata(InOutMetadata, NodeMetadataPrefix + TEXT("/window"), InCameraInfo.ClusterNodeInfo->WindowRect);

		// 5.8 compatibility: old "ndisplay/node" key, same value as "ndisplay/node/name". Remove after 5.9.
		InOutMetadata.Add(NodeMetadataPrefix, InCameraInfo.ClusterNodeInfo->Id);
	}

	//////////////////////////////////////////////////////////////////////////
	// Node Host

	FString FNodeHostToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		return InCameraInfo.ClusterNodeInfo->Host;
	}
} //~ namespace UE::DisplayClusterMoviePipeline
