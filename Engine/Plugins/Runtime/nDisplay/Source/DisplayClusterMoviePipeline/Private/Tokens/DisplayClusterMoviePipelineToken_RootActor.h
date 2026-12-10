// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tokens/IDisplayClusterMoviePipelineToken.h"

namespace UE::DisplayClusterMoviePipeline
{
	// A child token shares the metadata group of its parent and writes only its own key:
	// the actor placement is written by FActorToken alone.

	/**
	 * {ndisplay_actor}: root actor name. Metadata "ndisplay/actor/name".
	 * Also writes the root actor placement in the world: "ndisplay/actor/pos" and "ndisplay/actor/rot".
	 */
	class FActorToken : public IToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_actor"); }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/actor"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("name"); }
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override;
		//~ End IToken
	};

	/** {ndisplay_actor_class}: root actor class name. Metadata "ndisplay/actor/class". */
	class FActorClassToken : public FActorToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_actor_class"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT("class"); }
		virtual FString GetTokenValue(const FViewportCameraInfo& InCameraInfo) const override;

		// Own key only: the actor placement is written by FActorToken.
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override
		{
			IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);
		}
		//~ End IToken
	};

	/** 5.8 compatibility: {ndisplay_dcra}, same value as {ndisplay_actor}. Metadata "ndisplay/dcra". Remove after 5.9. */
	class FDcraToken final : public FActorToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_dcra"); }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/dcra"); }
		virtual const TCHAR* GetMetadataKeyName() const override { return TEXT(""); }

		// Own key only: the actor placement is written by FActorToken.
		virtual void GetFileMetadata(const FViewportCameraInfo& InCameraInfo, const FString& InMetadataPrefix, const IDisplayClusterViewport& InViewport, TMap<FString, FString>& InOutMetadata) const override
		{
			IToken::GetFileMetadata(InCameraInfo, InMetadataPrefix, InViewport, InOutMetadata);
		}
		//~ End IToken
	};

	/** 5.8 compatibility: {ndisplay_dcra_class}, same value as {ndisplay_actor_class}. Metadata "ndisplay/dcra/class". Remove after 5.9. */
	class FDcraClassToken final : public FActorClassToken
	{
	public:
		//~ Begin IToken
		virtual const TCHAR* GetTokenName() const override { return TEXT("ndisplay_dcra_class"); }
		virtual const TCHAR* GetMetadataKeyPath() const override { return TEXT("ndisplay/dcra"); }
		//~ End IToken
	};
} //~ namespace UE::DisplayClusterMoviePipeline
