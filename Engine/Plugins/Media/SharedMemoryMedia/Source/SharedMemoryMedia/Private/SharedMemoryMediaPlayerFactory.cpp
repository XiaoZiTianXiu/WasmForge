// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SharedMemoryMediaPlayerFactory.h"

#include "SharedMemoryMediaPlayer.h"


#define LOCTEXT_NAMESPACE "SharedMemoryMediaFactory"


FSharedMemoryMediaPlayerFactory::FSharedMemoryMediaPlayerFactory()
{
	// supported platforms
	SupportedPlatforms.Add(TEXT("Windows"));
	SupportedPlatforms.Add(TEXT("Linux"));
	SupportedPlatforms.Add(TEXT("Mac"));

	// supported schemes
	SupportedUriSchemes.Add(TEXT("dcsm"));
}

bool FSharedMemoryMediaPlayerFactory::CanPlayUrl(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const
{
	return GetPlayabilityConfidenceScore(Url, Options, OutWarnings, OutErrors) > 0 ? true : false;
}

int32 FSharedMemoryMediaPlayerFactory::GetPlayabilityConfidenceScore(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const
{
	FString Scheme;
	FString Location;

	// extract scheme
	if (!Url.Split(TEXT("://"), &Scheme, &Location, ESearchCase::CaseSensitive))
	{
		if (OutErrors != nullptr)
		{
			OutErrors->Add(LOCTEXT("NoSchemeFound", "No URI scheme found"));
		}

		return 0;
	}

	// see if the scheme is supported
	if (!SupportedUriSchemes.Contains(Scheme))
	{
		if (OutErrors != nullptr)
		{
			OutErrors->Add(FText::Format(LOCTEXT("SchemeNotSupported", "The URI scheme '{0}' is not supported"), FText::FromString(Scheme)));
		}

		return 0;
	}

	return 100;
}

TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> FSharedMemoryMediaPlayerFactory::CreatePlayer(IMediaEventSink& EventSink)
{
	return MakeShared<FSharedMemoryMediaPlayer>();
}

FText FSharedMemoryMediaPlayerFactory::GetDisplayName() const
{
	return LOCTEXT("MediaPlayerDisplayName", "Shared Memory Device Interface");
}

FName FSharedMemoryMediaPlayerFactory::GetPlayerName() const
{
	static FName PlayerName(TEXT("SharedMemoryMedia"));
	return PlayerName;
}

FGuid FSharedMemoryMediaPlayerFactory::GetPlayerPluginGUID() const
{
	return UE::SharedMemoryMedia::PlayerGuid;
}

const TArray<FString>& FSharedMemoryMediaPlayerFactory::GetSupportedPlatforms() const
{
	return SupportedPlatforms;
}

TArray<FString> FSharedMemoryMediaPlayerFactory::GetSupportedUriSchemes() const
{
	return SupportedUriSchemes;
}

bool FSharedMemoryMediaPlayerFactory::SupportsFeature(EMediaFeature Feature) const
{
	return Feature == EMediaFeature::VideoSamples;
}

#undef LOCTEXT_NAMESPACE
