// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tokens/DisplayClusterMoviePipelineToken_RootActor.h"
#include "Tokens/DisplayClusterMoviePipelineMetadataUtils.h"

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"

namespace UE::DisplayClusterMoviePipeline
{
	//////////////////////////////////////////////////////////////////////////
	// Actor

	FString FActorToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		return InCameraInfo.ClusterInfo->RootActorName;
	}

	void FActorToken::GetFileMetadata(
		const FViewportCameraInfo& InCameraInfo,
		const FString& InMetadataPrefix,
		const IDisplayClusterViewport& InViewport,
		TMap<FString, FString>& InOutMetadata) const
	{
		IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);

		// nullptr disables the metadata of this token, including the actor placement.
		const TCHAR* ActorMetadataKeyPath = FActorToken::GetMetadataKeyPath();

		// Root actor (stage) placement in the world.
		const FDisplayClusterViewport_Context* Context = FindContext(InCameraInfo, InViewport);
		if (ActorMetadataKeyPath && Context)
		{
			const FTransform& RootActorToWorld = Context->RootActorToWorld;
			const FString ActorMetadataPrefix = MakeMetadataKey(InMetadataPrefix, ActorMetadataKeyPath);

			AddVectorMetadata(InOutMetadata, ActorMetadataPrefix + TEXT("/pos"), RootActorToWorld.GetLocation());
			AddRotatorMetadata(InOutMetadata, ActorMetadataPrefix + TEXT("/rot"), RootActorToWorld.Rotator());
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// Actor Class

	FString FActorClassToken::GetTokenValue(const FViewportCameraInfo& InCameraInfo) const
	{
		return InCameraInfo.ClusterInfo->RootActorClassName;
	}
} //~ namespace UE::DisplayClusterMoviePipeline
