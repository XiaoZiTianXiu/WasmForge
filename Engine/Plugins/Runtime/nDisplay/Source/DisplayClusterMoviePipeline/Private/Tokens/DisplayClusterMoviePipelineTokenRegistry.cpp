// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tokens/DisplayClusterMoviePipelineTokenRegistry.h"
#include "Tokens/DisplayClusterMoviePipelineToken_ICVFX.h"
#include "Tokens/DisplayClusterMoviePipelineToken_Node.h"
#include "Tokens/DisplayClusterMoviePipelineToken_RootActor.h"
#include "Tokens/DisplayClusterMoviePipelineToken_Viewport.h"

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"

namespace UE::DisplayClusterMoviePipeline
{
	//////////////////////////////////////////////////////////////////////////
	// IToken

	void IToken::GetFileMetadata(
		const FViewportCameraInfo& InCameraInfo,
		const FString& InMetadataPrefix,
		const IDisplayClusterViewport& InViewport,
		TMap<FString, FString>& InOutMetadata) const
	{
		// nullptr disables the metadata of this token.
		const TCHAR* MetadataKeyPath = GetMetadataKeyPath();
		const TCHAR* MetadataKeyName = GetMetadataKeyName();
		if (!MetadataKeyPath || !MetadataKeyName)
		{
			return;
		}

		FString MetadataValue = GetTokenValue(InCameraInfo);
		if (!MetadataValue.IsEmpty())
		{
			InOutMetadata.Add(MakeMetadataKey(InMetadataPrefix, MetadataKeyPath, MetadataKeyName), MoveTemp(MetadataValue));
		}
	}

	FString IToken::MakeMetadataKey(const FString& InMetadataPrefix, const TCHAR* InKeyPath, const TCHAR* InKeyName)
	{
		FString MetadataKey = InMetadataPrefix;
		for (const TCHAR* Segment : { InKeyPath, InKeyName })
		{
			if (Segment && *Segment)
			{
				MetadataKey += TEXT('/');
				MetadataKey += Segment;
			}
		}

		return MetadataKey;
	}

	const FDisplayClusterViewport_Context* IToken::FindContext(const FViewportCameraInfo& InCameraInfo, const IDisplayClusterViewport& InViewport)
	{
		const TArray<FDisplayClusterViewport_Context>& Contexts = InViewport.GetContexts();

		return Contexts.IsValidIndex(InCameraInfo.ContextNum) ? &Contexts[InCameraInfo.ContextNum] : nullptr;
	}

	//////////////////////////////////////////////////////////////////////////
	// FTokenRegistry

	const FTokenRegistry& FTokenRegistry::Get()
	{
		static const FTokenRegistry Registry;
		return Registry;
	}

	FTokenRegistry::FTokenRegistry()
	{
		// The registration order is the order of the filename arguments and the file metadata.
		Tokens =
		{
			MakeShared<FActorToken>(),
			MakeShared<FActorClassToken>(),

			MakeShared<FNodeToken>(),
			MakeShared<FNodeHostToken>(),

			MakeShared<FViewportToken>(),
			MakeShared<FViewportICVFXToken>(),
			MakeShared<FViewportEyeToken>(),

			
			// Metadata only tokens
			MakeShared<FViewportViewDataToken>(),
			MakeShared<FViewportICVFXCameraToken>(),

			// 5.8 compatibility. Remove after 5.9.
			MakeShared<FDcraToken>(),
			MakeShared<FDcraClassToken>(),
		};

		// The ordered list of token names used to make camera name for nDisplay viewports.
		static const TArray<FString> CameraNameTokenNames = {
			TEXT("ndisplay_node"),
			TEXT("ndisplay_viewport"),
			TEXT("ndisplay_viewport_icvfx"),
			TEXT("ndisplay_viewport_eye")
		};

		for (const FString& TokenNameIt : CameraNameTokenNames)
		{
			const TSharedPtr<const IToken> CameraNameToken = FindToken(TokenNameIt);
			if (CameraNameToken.IsValid())
			{
				CameraNameTokens.Add(CameraNameToken.ToSharedRef());
			}
		}
	}

	TSharedPtr<const IToken> FTokenRegistry::FindToken(const FStringView InTokenName) const
	{
		if (!InTokenName.IsEmpty())
		{
			for (const TSharedRef<const IToken>& Token : Tokens)
			{
				if (InTokenName.Equals(Token->GetTokenName(), ESearchCase::CaseSensitive))
				{
					return Token;
				}
			}
		}

		return nullptr;
	}
} //~ namespace UE::DisplayClusterMoviePipeline
